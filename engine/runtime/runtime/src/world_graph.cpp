// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/runtime/world_graph.hpp>

#include <wmoge/core/assert.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_draw/debug_draw.hpp>
#include <wmoge/ecs/world.hpp>
#include <wmoge/jobs/job_registry.hpp>
#include <wmoge/jobs/job_system.hpp>

#include <iterator>

namespace wmoge::runtime {

    namespace {

        using detail::WorldList;
        using detail::WorldNode;

        constexpr StringView    BEGIN   = "begin";
        constexpr StringView    END     = "end";
        constexpr ecs::ListKind LISTS[] = {ecs::ListKind::Logic, ecs::ListKind::Tick, ecs::ListKind::Frame};
        constexpr StringView    NAMES[] = {"world logic", "world tick", "world frame"};
        static_assert(std::size(LISTS) == ecs::detail::LIST_COUNT && std::size(NAMES) == ecs::detail::LIST_COUNT);

        // Registered systems keep no text, so jobs are named by the position in their list.
        using JobName = FixedString<16>;

        [[nodiscard]] JobName get_name(u32 index) noexcept {
            return format<JobName::capacity()>("{}", index);
        }

        /** @brief Name of the job that prepares a system before its batches. */
        [[nodiscard]] JobName get_prepare_name(u32 index) noexcept {
            return format<JobName::capacity()>("{}.prepare", index);
        }

        /** @brief Messages are grouped in a job of their own. Finding chunks is short enough for the count function. */
        [[nodiscard]] bool has_prepare_job(const ecs::SystemNode& node) noexcept {
            return node.has_messages && node.parallel != ecs::Parallel::Single;
        }

#if WG_ENABLE_NON_RETAIL
        [[nodiscard]] debug_draw::DrawList to_draw_list(ecs::ListKind list) noexcept {
            switch (list) {
                case ecs::ListKind::Logic:
                    return debug_draw::DrawList::Logic;
                case ecs::ListKind::Tick:
                    return debug_draw::DrawList::Tick;
                case ecs::ListKind::Frame:
                    break;
            }

            return debug_draw::DrawList::Frame;
        }
#endif

        void begin_list(jobs::JobContext&, void* data) noexcept {
            WorldList& list = *static_cast<WorldList*>(data);
#if WG_ENABLE_NON_RETAIL
            if (list.shapes) {
                list.shapes->begin_list(to_draw_list(list.kind));
            }
#endif
            list.run->emplace(*list.world, list.kind, list.step);
            if (list.kind == ecs::ListKind::Tick) {
                ++list.step.tick;
            }
        }

        void end_list(jobs::JobContext&, void* data) noexcept {
            WorldList& list = *static_cast<WorldList*>(data);
            list.run->reset();
#if WG_ENABLE_NON_RETAIL
            if (list.shapes) {
                list.shapes->end_list(to_draw_list(list.kind));
            }
#endif
        }

        void sync(jobs::JobContext&, void* data) noexcept {
            (*static_cast<WorldNode*>(data)->run)->sync();
        }

        void run_single(jobs::JobContext& context, void* data) noexcept {
            const WorldNode& node = *static_cast<WorldNode*>(data);
            ecs::WorldRun&   run  = **node.run;
            for (u32 batch = 0, count = run.prepare(node.index); batch < count; ++batch) {
                run.execute(node.index, batch, context.get_scratch(), context.get_worker_index());
            }
        }

        void prepare(jobs::JobContext&, void* data) noexcept {
            WorldNode& node  = *static_cast<WorldNode*>(data);
            node.batch_count = (*node.run)->prepare(node.index);
        }

        [[nodiscard]] u32 get_batch_count(void* data) noexcept {
            return static_cast<const WorldNode*>(data)->batch_count;
        }

        [[nodiscard]] u32 prepare_batches(void* data) noexcept {
            const WorldNode& node = *static_cast<WorldNode*>(data);
            return (*node.run)->prepare(node.index);
        }

        /** @brief Every chunk of the job has one batch, because its scratch memory is reset only afterwards. */
        void run_batch(jobs::JobContext& context, void* data) noexcept {
            const WorldNode& node  = *static_cast<WorldNode*>(data);
            const u32        batch = context.get_range().begin;
            (*node.run)->execute(node.index, batch, context.get_scratch(), context.get_worker_index());
        }

        [[nodiscard]] Status add_jobs(jobs::JobRegistry& registry, const ecs::SystemNode& node, u32 index) noexcept {
            const StringId name = StringId::from_string(get_name(index));
            if (node.is_sync) {
                return registry.add_single(name, &sync);
            }

            if (node.parallel == ecs::Parallel::Single) {
                return registry.add_single(name, &run_single);
            }

            if (has_prepare_job(node)) {
                WG_TRY(registry.add_single(StringId::from_string(get_prepare_name(index)), &prepare));
                return registry.add_parallel(name, &run_batch, {.count = &get_batch_count});
            }

            return registry.add_parallel(name, &run_batch, {.count = &prepare_batches});
        }

        [[nodiscard]] Result<jobs::JobGraph> compile_list(
            Allocator&                  allocator,
            const ecs::WorldDefinition& definition,
            ecs::ListKind               list,
            StringView                  graph_name
        ) noexcept {
            const u32 size             = definition.size(list);
            usize     dependency_count = usize{size} * 3; // Of `begin`, preparations and `end`.
            for (u32 i = 0; i < size; ++i) {
                dependency_count += definition.get_node(list, i).dependencies.size();
            }

            // Descriptions refer to these names, so they must not move.
            Array<JobName>           names(allocator);
            Array<JobName>           prepare_names(allocator);
            Array<StringView>        dependencies(allocator);
            Array<jobs::JobNodeDesc> nodes(allocator);
            Array<bool>              is_last(allocator); ///< No entry waits for this one.
            WG_TRY(names.try_reserve(size, WG_ALLOC_META("world graph compilation")));
            WG_TRY(prepare_names.try_reserve(size, WG_ALLOC_META("world graph compilation")));
            WG_TRY(dependencies.try_reserve(dependency_count, WG_ALLOC_META("world graph compilation")));
            WG_TRY(nodes.try_reserve(usize{size} * 2 + 2, WG_ALLOC_META("world graph compilation")));
            WG_TRY(is_last.try_reserve(size, WG_ALLOC_META("world graph compilation")));

            jobs::JobRegistry registry(allocator);
            WG_TRY(registry.initialize({.max_jobs = size * 2 + 2, .max_accesses = 0}));
            for (u32 i = 0; i < size; ++i) {
                names.push_back(get_name(i));
                prepare_names.push_back(get_prepare_name(i));
                is_last.push_back(true);
            }

            WG_TRY(registry.add_single(StringId::from_string(BEGIN), &begin_list));
            WG_TRY(registry.add_single(StringId::from_string(END), &end_list));
            nodes.push_back({.name = BEGIN, .after = {}, .grain = {}, .priority = {}});

            for (u32 i = 0; i < size; ++i) {
                const ecs::SystemNode node = definition.get_node(list, i);
                WG_TRY(add_jobs(registry, node, i));
                const usize first = dependencies.size();
                for (const u32 dependency : node.dependencies) {
                    dependencies.push_back(names[dependency]);
                    is_last[dependency] = false;
                }

                if (node.dependencies.empty()) {
                    dependencies.push_back(BEGIN);
                }

                Span<const StringView> after = dependencies.as_span().subspan(first);
                if (has_prepare_job(node)) {
                    nodes.push_back({.name = prepare_names[i], .after = after, .grain = {}, .priority = {}});
                    dependencies.push_back(prepare_names[i]);
                    after = dependencies.as_span().last(1);
                }

                nodes.push_back({.name = names[i], .after = after, .grain = {}, .priority = {}});
            }

            const usize first = dependencies.size();
            for (u32 i = 0; i < size; ++i) {
                if (is_last[i]) {
                    dependencies.push_back(names[i]);
                }
            }

            const Span<const StringView> last = dependencies.as_span().subspan(first);
            nodes.push_back({.name = END, .after = last, .grain = {}, .priority = {}});
            return jobs::compile(registry, {.name = graph_name, .nodes = nodes});
        }

    } // namespace

    Status WorldGraph::initialize(const ecs::WorldDefinition& definition) noexcept {
        WG_VERIFY(!m_definition, "The world graph is already initialized");
        m_definition = &definition;
        for (const ecs::ListKind list : LISTS) {
            if (definition.size(list)) {
                const StringView       name  = NAMES[static_cast<u32>(list)];
                Result<jobs::JobGraph> graph = compile_list(m_allocator, definition, list, name);
                if (!graph) {
                    return graph.status();
                }

                m_graphs[static_cast<u32>(list)].emplace(std::move(graph).value());
            }
        }

        return StatusCode::Ok;
    }

    Status
    WorldGraphInstance::initialize(const WorldGraph& graph, ecs::World& world, debug_draw::DebugDraw* shapes) noexcept {
        WG_VERIFY(!m_world, "The world graph instance is already initialized");
        WG_VERIFY(&world.get_definition() == graph.m_definition, "The world was created with another definition");
        m_world                                = &world;
        const ecs::WorldDefinition& definition = world.get_definition();
        const usize                 count      = definition.get_nodes().size();
        if (!count) {
            return StatusCode::Ok;
        }

        WG_TRY(m_nodes.try_reserve(count, WG_ALLOC_META("world graph nodes")));
        for (const ecs::ListKind list : LISTS) {
            const auto& job_graph = graph.m_graphs[static_cast<u32>(list)];
            if (!job_graph) {
                continue;
            }

            WorldList&              world_list = m_lists[static_cast<u32>(list)];
            jobs::JobGraphInstance& instance   = world_list.jobs;
            world_list.world                   = &world;
            world_list.shapes                  = shapes;
            world_list.run                     = &m_run;
            world_list.kind                    = list;
            WG_TRY(instance.initialize(*job_graph));
            WG_VERIFY(instance.bind(StringId::from_string(BEGIN), &world_list));
            WG_VERIFY(instance.bind(StringId::from_string(END), &world_list));
            for (u32 i = 0; i < definition.size(list); ++i) {
                m_nodes.push_back({.run = &m_run, .index = i});
                WorldNode& node = m_nodes.back();
                WG_VERIFY(instance.bind(StringId::from_string(get_name(i)), &node));
                if (has_prepare_job(definition.get_node(list, i))) {
                    WG_VERIFY(instance.bind(StringId::from_string(get_prepare_name(i)), &node));
                }
            }
        }

        return StatusCode::Ok;
    }

    jobs::JobGraphInstance* WorldGraphInstance::prepare(ecs::ListKind list, const ecs::Step& first_step) noexcept {
        WG_VERIFY(m_world, "The world graph instance is not initialized");
        if (!m_world->get_definition().size(list)) {
            return nullptr;
        }

        WorldList& world_list = m_lists[static_cast<u32>(list)];
        world_list.step       = first_step;
        return &world_list.jobs;
    }

    void WorldGraphInstance::run(jobs::JobSystem& jobs, ecs::ListKind list, const ecs::Step& step) noexcept {
        WG_PROFILE_SCOPE("run world list");
        if (jobs::JobGraphInstance* const instance = prepare(list, step)) {
            jobs.execute(*instance);
        }
    }

} // namespace wmoge::runtime
