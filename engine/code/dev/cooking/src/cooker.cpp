// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/cooking/cooker.hpp>

#include "key_builder_internal.hpp"

#include <wmoge/asset_tools/asset_file.hpp>
#include <wmoge/compression/high_compression.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/reflection/asset_refs.hpp>
#include <wmoge/schema/schema.hpp>

#include <algorithm>
#include <bit>
#include <chrono>
#include <deque>
#include <map>
#include <memory>
#include <optional>

namespace wmoge::cooking {

    namespace {

        using serialization_tools::Diagnostics;

        constexpr usize MAX_TASKS = 256; ///< Tasks in flight. Limits open files and memory.

        enum class NodeState : u8 {
            Preparing, ///< Reads the asset file and declares inputs.
            Waiting,   ///< Needs the results of other assets.
            Cooking,
            Done,
            Failed,
        };

        class Cooker;

        /** @brief One result. A running task owns it, otherwise the main thread does. */
        struct Node {
            Cooker*                          cooker = nullptr;
            asset::AssetId                   id;
            NodeState                        state     = NodeState::Preparing;
            const asset_tools::ContentEntry* entry     = nullptr; ///< Asset file, or that of the owner.
            Node*                            owner     = nullptr; ///< Null except for derived assets.
            const AssetProcessor*            processor = nullptr;
            DerivedAsset                     derived;

            // Only until the asset is cooked.
            asset_tools::AssetFile                   file;
            std::unique_ptr<reflection::OwnedObject> data;
            std::unique_ptr<reflection::OwnedObject> settings;
            std::optional<reflection::ObjectView>    settings_view;

            Fingerprint                          contents{}; ///< Hash of the asset file or the parameters.
            AssetInputs                          inputs;
            std::vector<DerivedAsset>            declared; ///< Derived assets that still need their nodes.
            std::vector<Node*>                   children; ///< Derived assets.
            std::map<std::string, Fingerprint>   file_inputs;
            std::map<asset::AssetId, AssetInput> asset_inputs;
            std::vector<Node*>                   waiting_for; ///< Asset inputs.
            std::vector<Node*>                   waiters;     ///< Assets with this one as an input.
            usize                                missing_input_count = 0;

            Fingerprint      key{};
            ddc::CookedTable table;
            bool             was_cached  = false;
            bool             is_packaged = false;
            Diagnostics      diagnostics;
            Status           status;
        };

        [[nodiscard]] StringView get_type_name(const Node& node) {
            return node.owner ? StringView(node.derived.type->name) : StringView(node.entry->type);
        }

        /** @brief Return the name of an asset in messages. */
        [[nodiscard]] std::string get_name(const Node& node) {
            const std::string derived = node.owner ? " (" + node.derived.kind + " " + node.derived.key + ")" : "";
            return "'" + node.entry->path + "'" + derived;
        }

        /** @brief Return the field with a reference to an asset, or an empty text. */
        [[nodiscard]] std::string find_field(const Node& node, asset::AssetId target) {
            std::string path;
            if (node.data) {
                reflection::visit_asset_refs(node.data->view(), [&](const reflection::AssetRefField& field) {
                    if (path.empty() && field.asset_id() == target.uuid()) {
                        path = field.path();
                    }
                });
            }

            return path;
        }

        class Cooker {
        public:
            explicit Cooker(const CookerDesc& desc)
                : m_desc(desc) {}

            [[nodiscard]] bool
            run(const std::vector<asset::AssetId>& roots,
                CookResult&                        out_result,
                asset_tools::ProblemList&          out_problems);

        private:
            // Main thread.
            Node* request(asset::AssetId id);
            void finish_prepare(Node& node);
            void finish_cook(Node& node);
            void finish(Node& node, NodeState state);
            void schedule_cook(Node& node);
            void report_input_cycles();
            void collect(const std::vector<Node*>& roots, CookResult& out_result);
            void run_tasks();
            void submit(Node& node);

            // Workers.
            static void run_task(jobs::JobContext& context, void* data);
            [[nodiscard]] bool prepare(Node& node) const;
            [[nodiscard]] bool read_asset_file(Node& node) const;
            [[nodiscard]] bool cook(Node& node) const;
            [[nodiscard]] Fingerprint compute_key(const Node& node) const;
            [[nodiscard]] AssetView get_view(const Node& node) const;

        private:
            const CookerDesc&                               m_desc;
            SystemAllocator                                 m_allocator{0};
            jobs::CompletionQueue                           m_completions;
            std::map<asset::AssetId, std::unique_ptr<Node>> m_nodes;
            std::deque<Node*>                               m_ready;
            usize                                           m_running = 0;
            Diagnostics                                     m_problems; ///< Those that belong to no asset.
        };

        bool Cooker::run(
            const std::vector<asset::AssetId>& roots,
            CookResult&                        out_result,
            asset_tools::ProblemList&          out_problems
        ) {
            out_result = {};
            if (const Status status = m_completions.initialize({m_allocator, MAX_TASKS}); !status) {
                m_problems.add(0, {}, fmt::format("cannot start cooking: {}", status));
                out_problems.push_back(std::move(m_problems));
                return false;
            }

            std::vector<Node*> root_nodes;
            for (const asset::AssetId id : roots) {
                if (Node* const node = request(id)) {
                    root_nodes.push_back(node);
                } else {
                    m_problems.add(0, {}, fmt::format("the root {} does not exist", id.uuid()));
                }
            }

            run_tasks();
            report_input_cycles();
            collect(root_nodes, out_result);

            // Sorting by file makes the output independent of the order in which tasks finish.
            const usize problem_count = out_problems.size();
            if (!m_problems.empty()) {
                out_problems.push_back(std::move(m_problems));
            }

            for (auto& [id, node] : m_nodes) {
                if (!node->diagnostics.empty()) {
                    out_problems.push_back(std::move(node->diagnostics));
                }
            }

            const auto added = out_problems.begin() + static_cast<std::ptrdiff_t>(problem_count);
            std::stable_sort(added, out_problems.end(), [](const Diagnostics& left, const Diagnostics& right) {
                return left.file < right.file;
            });
            return out_problems.size() == problem_count;
        }

        Node* Cooker::request(asset::AssetId id) {
            if (const auto it = m_nodes.find(id); it != m_nodes.end()) {
                return it->second.get();
            }

            const asset_tools::ContentEntry* const entry = m_desc.index.find(id);
            if (!entry) {
                return nullptr;
            }

            Node& node            = *m_nodes.emplace(id, std::make_unique<Node>()).first->second;
            node.cooker           = this;
            node.id               = id;
            node.entry            = entry;
            node.processor        = &m_desc.processors.get(entry->type);
            node.diagnostics.file = entry->path;
            m_ready.push_back(&node);
            return &node;
        }

        void Cooker::run_tasks() {
            while (!m_ready.empty() || m_running) {
                while (!m_ready.empty() && m_running < MAX_TASKS) {
                    Node& node = *m_ready.front();
                    m_ready.pop_front();
                    submit(node);
                }

                jobs::Completion completions[32];
                const usize      count = m_completions.poll(completions);
                if (!count && m_running) {
                    static_cast<void>(m_completions.wait(std::chrono::milliseconds(100)));
                }

                for (const jobs::Completion& completion : Span<const jobs::Completion>(completions).first(count)) {
                    --m_running;
                    Node& node = *std::bit_cast<Node*>(static_cast<std::uintptr_t>(completion.user_data));
                    if (!completion.status || !node.status) {
                        finish(node, NodeState::Failed);
                    } else if (node.state == NodeState::Preparing) {
                        finish_prepare(node);
                    } else {
                        finish_cook(node);
                    }
                }
            }
        }

        void Cooker::submit(Node& node) {
            const jobs::TaskDesc task{
                .function  = &Cooker::run_task,
                .data      = &node,
                .queue     = &m_completions,
                .user_data = std::bit_cast<std::uintptr_t>(&node),
            };
            const Status status = m_desc.jobs.submit(task);
            if (status) {
                ++m_running;
            } else if (status == StatusCode::OutOfCapacity && m_running) {
                m_ready.push_front(&node);
                static_cast<void>(m_completions.wait(std::chrono::milliseconds(100)));
            } else {
                node.diagnostics.add(0, {}, fmt::format("cannot start a task: {}", status));
                finish(node, NodeState::Failed);
            }
        }

        void Cooker::run_task(jobs::JobContext&, void* data) {
            Node&      node = *static_cast<Node*>(data);
            const bool is_ok =
                node.state == NodeState::Preparing ? node.cooker->prepare(node) : node.cooker->cook(node);
            node.status = is_ok ? StatusCode::Ok : StatusCode::InvalidArgument;
        }

        bool Cooker::prepare(Node& node) const {
            if (!node.owner && !read_asset_file(node)) {
                return false;
            }

            for (const std::string& location : node.inputs.files) {
                const std::string path = asset_tools::resolve_path(node.entry->path, location);
                Fingerprint       hash;
                if (const Status status = m_desc.hashes.get(path, hash); !status) {
                    node.diagnostics.add(0, {}, fmt::format("cannot read '{}': {}", path, status));
                }

                node.file_inputs.emplace(path, hash);
            }

            return node.diagnostics.empty();
        }

        bool Cooker::read_asset_file(Node& node) const {
            if (!node.file.read(m_desc.files, m_desc.types, node.entry->path, node.diagnostics)) {
                return false;
            }

            if (node.file.get_id() != node.id) {
                node.diagnostics.add(0, "id", "the file changed while it was cooked. Cook again");
                return false;
            }

            const serialization_tools::Document& document = node.file.get_document();
            KeyBuilder                           builder;
            node.data = std::make_unique<reflection::OwnedObject>(*node.file.get_type().description);
            if (document.has_data() || !document.import_info()) {
                static_cast<void>(document.read(node.data->view(), node.diagnostics));
            }

            builder.add(node.data->view());
            if (const serialization_tools::ImportInfo* const import = document.import_info()) {
                const asset_tools::Importer* const importer = m_desc.importers.find(import->importer);
                if (!importer) {
                    node.diagnostics.add(0, "import.importer", "the importer " + import->importer + " is unknown");
                    return false;
                }

                node.inputs.files.push_back(import->source);
                builder.add(StringView(import->importer));
                builder.add(StringView(import->source));
                builder.add(StringView(import->part));
                if (const schema_tools::Description* const type = importer->get_settings_type()) {
                    node.settings = std::make_unique<reflection::OwnedObject>(*type);
                    node.settings_view.emplace(node.settings->view());
                    static_cast<void>(document.read_import_settings(*node.settings_view, node.diagnostics));
                    builder.add(*node.settings_view);
                }
            }

            if (!node.diagnostics.empty()) {
                return false;
            }

            node.contents    = builder.finish();
            const bool is_ok = node.processor->declare(get_view(node), node.inputs, node.declared, node.diagnostics);
            return is_ok && node.diagnostics.empty();
        }

        AssetView Cooker::get_view(const Node& node) const {
            return {
                .id       = node.id,
                .path     = node.entry->path,
                .data     = node.data->view(),
                .import   = node.file.get_document().import_info(),
                .settings = node.settings_view ? &*node.settings_view : nullptr,
            };
        }

        void Cooker::finish_prepare(Node& node) {
            for (DerivedAsset& declared : node.declared) {
                WG_VERIFY(declared.type);
                const asset::AssetId id = make_derived_id(node.id, declared.kind, declared.key);
                const auto [it, is_new] = m_nodes.emplace(id, nullptr);
                if (!is_new) {
                    const std::string name = declared.kind + " " + declared.key;
                    node.diagnostics.add(0, {}, "the processor declared the derived asset '" + name + "' twice");
                    continue;
                }

                it->second             = std::make_unique<Node>();
                Node& child            = *it->second;
                child.cooker           = this;
                child.id               = id;
                child.entry            = node.entry;
                child.owner            = &node;
                child.processor        = node.processor;
                child.derived          = std::move(declared);
                child.inputs           = child.derived.inputs;
                child.diagnostics.file = node.entry->path;
                KeyBuilder builder;
                builder.add(StringView(child.derived.kind));
                builder.add(StringView(child.derived.key));
                builder.add(Span<const byte>(child.derived.parameters));
                child.contents = builder.finish();
                node.children.push_back(&child);
                m_ready.push_back(&child);
            }

            node.declared.clear();
            node.state = NodeState::Waiting;
            std::ranges::sort(node.inputs.assets);
            const auto repeated = std::ranges::unique(node.inputs.assets);
            node.inputs.assets.erase(repeated.begin(), repeated.end());
            bool is_failed = !node.diagnostics.empty();
            for (const asset::AssetId id : node.inputs.assets) {
                Node* const input = request(id);
                if (!input) {
                    const std::string field = find_field(node, id);
                    node.diagnostics.add(0, field, fmt::format("needs the asset {}, which does not exist", id.uuid()));
                    is_failed = true;
                } else if (input->state == NodeState::Failed) {
                    is_failed = true;
                } else {
                    node.waiting_for.push_back(input);
                    if (input->state != NodeState::Done) {
                        input->waiters.push_back(&node);
                        ++node.missing_input_count;
                    }
                }
            }

            if (is_failed) {
                finish(node, NodeState::Failed);
            } else if (!node.missing_input_count) {
                schedule_cook(node);
            }
        }

        void Cooker::schedule_cook(Node& node) {
            for (const Node* const input : node.waiting_for) {
                node.asset_inputs.emplace(
                    input->id,
                    AssetInput{.path = m_desc.cache.get_path(input->key), .table = &input->table}
                );
            }

            node.key   = compute_key(node);
            node.state = NodeState::Cooking;
            m_ready.push_back(&node);
        }

        Fingerprint Cooker::compute_key(const Node& node) const {
            const schema_tools::Description& type = node.owner ? *node.derived.type : *node.file.get_type().description;
            KeyBuilder                       builder;
            builder.add(u64{ddc::COOKED_ASSET_VERSION});
            builder.add(u64{compression::get_high_compression_version()});
            builder.add(StringView(m_desc.target));
            builder.add(std::bit_cast<Fingerprint>(node.id.uuid()));
            builder.add(StringView(type.name));
            builder.add(type.cooked().layout);
            builder.add(u64{node.processor->get_version()});
            builder.add(node.contents);
            builder.add(u64{node.file_inputs.size()});
            for (const auto& [path, hash] : node.file_inputs) {
                builder.add(StringView(path));
                builder.add(hash);
            }

            builder.add(u64{node.waiting_for.size()});
            for (const Node* const input : node.waiting_for) {
                builder.add(input->key);
            }

            return builder.finish();
        }

        bool Cooker::cook(Node& node) const {
            Status status = m_desc.cache.find(node.key, m_desc.check_blocks, node.table);
            if (status) {
                node.was_cached = true;
                return true;
            }

            if (status != StatusCode::NotFound) {
                node.diagnostics
                    .add(0, {}, fmt::format("cannot read '{}': {}", m_desc.cache.get_path(node.key), status));
                return false;
            }

            CookContext context(m_desc.files, node.file_inputs, node.asset_inputs, m_desc.target, node.diagnostics);
            context.get_content().id = node.id;
            const bool is_ok         = node.owner ? node.processor->cook_derived(node.derived, context)
                                                  : node.processor->cook(get_view(node), context);
            if (!is_ok || !node.diagnostics.empty()) {
                if (node.diagnostics.empty()) {
                    context.report("the processor failed without a reason");
                }

                return false;
            }

            if (context.get_content().type != get_type_name(node)) {
                context.report("the processor returned the type '" + context.get_content().type + "'");
                return false;
            }

            std::vector<byte> file;
            status = ddc::build_cooked_file(context.get_content(), file);
            if (status) {
                status = m_desc.cache.store(node.key, file);
            }

            if (status) {
                status = m_desc.cache.find(node.key, false, node.table);
            }

            if (!status) {
                context.report(fmt::format("cannot store the result: {}", status));
            }

            return status.is_ok();
        }

        void Cooker::finish_cook(Node& node) {
            for (const ddc::CookedDependency& dependency : node.table.get().dependencies) {
                const asset::AssetId id(std::bit_cast<Uuid>(dependency.id));
                const Node* const    target   = request(id);
                const Node* const    family   = node.owner ? node.owner : &node;
                const bool           is_valid = target && (!target->owner || target->owner == family);
                if (!is_valid) {
                    const std::string reason = target ? "belongs to another asset" : "does not exist";
                    node.diagnostics
                        .add(0, find_field(node, id), fmt::format("the referenced asset {} {}", id.uuid(), reason));
                } else if (StringId::from_string(get_type_name(*target)).hash() != dependency.type) {
                    const std::string type(get_type_name(*target));
                    node.diagnostics.add(0, find_field(node, id), get_name(*target) + " has the type " + type);
                }
            }

            finish(node, NodeState::Done);
        }

        void Cooker::finish(Node& node, NodeState state) {
            node.state = state;
            node.data.reset();
            node.settings.reset();
            node.settings_view.reset();
            const std::vector<Node*> waiters = std::move(node.waiters);
            node.waiters.clear();
            for (Node* const waiter : waiters) {
                if (waiter->state != NodeState::Waiting) {
                    continue;
                }

                // The failed input was reported, so the assets that need it stay silent.
                if (state == NodeState::Failed) {
                    finish(*waiter, NodeState::Failed);
                } else if (--waiter->missing_input_count == 0) {
                    schedule_cook(*waiter);
                }
            }
        }

        void Cooker::report_input_cycles() {
            std::map<const Node*, const Node*> visited; // Each node with the start of the walk that found it.
            for (const auto& [id, start] : m_nodes) {
                std::vector<Node*> chain;
                Node*              node = start.get();
                while (node && node->state == NodeState::Waiting && visited.emplace(node, start.get()).second) {
                    chain.push_back(node);
                    const auto next = std::ranges::find_if(node->waiting_for, [](const Node* input) {
                        return input->state == NodeState::Waiting;
                    });
                    node            = next != node->waiting_for.end() ? *next : nullptr;
                }

                const auto first = std::ranges::find(chain, node);
                if (first == chain.end()) {
                    continue;
                }

                std::string message = "assets need the contents of each other: ";
                for (auto it = first; it != chain.end(); ++it) {
                    message += get_name(**it) + " -> ";
                }

                node->diagnostics.add(0, {}, message + get_name(*node));
            }
        }

        void Cooker::collect(const std::vector<Node*>& roots, CookResult& out_result) {
            struct Step {
                Node* node;
                u32   next = 0; ///< Dependency to visit.
            };

            // Mark everything that the roots contain.
            std::vector<Node*> pending = roots;
            std::vector<Node*> packaged;
            while (!pending.empty()) {
                Node& node = *pending.back();
                pending.pop_back();
                if (node.is_packaged) {
                    continue;
                }

                node.is_packaged = true;
                packaged.push_back(&node);
                pending.insert(pending.end(), node.children.begin(), node.children.end());
                if (node.state == NodeState::Done) {
                    for (const ddc::CookedDependency& dependency : node.table.get().dependencies) {
                        const auto it = m_nodes.find(asset::AssetId(std::bit_cast<Uuid>(dependency.id)));
                        if (it != m_nodes.end()) {
                            pending.push_back(it->second.get());
                        }
                    }
                }
            }

            // Follow ordinary references. An asset that is still on the path closes a cycle.
            std::map<const Node*, bool> is_open;
            for (Node* const start : packaged) {
                std::vector<Step> path;
                if (start->state == NodeState::Done && is_open.emplace(start, true).second) {
                    path.push_back({start});
                }

                while (!path.empty()) {
                    Step&       step         = path.back();
                    const auto& dependencies = step.node->table.get().dependencies;
                    if (step.next == dependencies.count) {
                        is_open[step.node] = false;
                        path.pop_back();
                        continue;
                    }

                    const ddc::CookedDependency& dependency = dependencies.view()[step.next++];
                    const auto                   it = m_nodes.find(asset::AssetId(std::bit_cast<Uuid>(dependency.id)));
                    if (dependency.on_demand || it == m_nodes.end() || it->second->state != NodeState::Done) {
                        continue;
                    }

                    Node* const target = it->second.get();
                    if (is_open.emplace(target, true).second) {
                        path.push_back({target});
                    } else if (is_open[target]) {
                        std::string message = "assets reference each other: ";
                        for (auto at = std::ranges::find(path, target, &Step::node); at != path.end(); ++at) {
                            message += get_name(*at->node) + " -> ";
                        }

                        target->diagnostics
                            .add(0, {}, message + get_name(*target) + ". Mark one reference as on_demand");
                    }
                }
            }

            for (const auto& [id, node] : m_nodes) {
                if (node->state == NodeState::Done) {
                    ++(node->was_cached ? out_result.reused_count : out_result.cooked_count);
                }
            }

            std::ranges::sort(packaged, {}, &Node::id);
            for (Node* const node : packaged) {
                if (node->state == NodeState::Done) {
                    out_result.entries.push_back(
                        {.path = m_desc.cache.get_path(node->key), .table = std::move(node->table)}
                    );
                }
            }
        }

    } // namespace

    bool cook_assets(
        const CookerDesc&                  desc,
        const std::vector<asset::AssetId>& roots,
        CookResult&                        out_result,
        asset_tools::ProblemList&          out_problems
    ) {
        return Cooker(desc).run(roots, out_result, out_problems);
    }

} // namespace wmoge::cooking
