// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "file_utils_internal.hpp"
#include "log_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/project/runtime_loader.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/runtime/runtime_files_source.generated.hpp>
#include <wmoge/serialization/cooked_file.hpp>
#include <wmoge/serialization_tools/cooking.hpp>
#include <wmoge/serialization_tools/document.hpp>
#include <wmoge/yaml/yaml.hpp>

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <utility>

namespace wmoge::project {

    namespace {

        using reflection::ObjectView;
        using runtime::FrameFileSource;
        using runtime::GroupFileSource;
        using runtime::ListEntrySource;
        using runtime::WorldFileSource;
        using serialization_tools::Diagnostics;

        constexpr const char* ROOTS[]       = {"project:/", "engine:/"};
        constexpr const char* WORLDS_FOLDER = "frame/worlds";
        constexpr const char* GROUPS_FOLDER = "frame/groups";

        /** @brief Position of an entry in its file. */
        [[nodiscard]] u32 get_line(const yaml::Node& root, const std::string& list, usize index) {
            const yaml::Node* const node = root.find(list);
            return node && index < node->children.size() ? node->children[index].line : 0;
        }

        /** @brief Return the kind of world that a file describes. */
        [[nodiscard]] std::string get_kind(const std::string& path) {
            const StringView name = io::get_file_name(path);
            return std::string(name.substr(0, name.rfind('.')));
        }

        /** @brief Reads files of the project or the engine and collects their problems. */
        class RuntimeFileReader {
        public:
            explicit RuntimeFileReader(io::FileSystem& files)
                : m_files(files) {
                read_groups();
            }

            /** @brief Read a file with the jobs of a frame. Return false if it is not usable. */
            [[nodiscard]] bool read_frame(const std::string& path, FrameFileSource& out_frame) {
                yaml::Node root;
                return read_file(path, ObjectView(out_frame), root);
            }

            /** @brief Read a kind of world and replace its groups. */
            [[nodiscard]] bool read_world(const std::string& kind, WorldFileSource& out_world) {
                yaml::Node root;
                if (!read_file(std::string(WORLDS_FOLDER) + "/" + kind + ".yaml", ObjectView(out_world), root)) {
                    return false;
                }

                Diagnostics& problems = m_problems.back();
                if (out_world.world != kind) {
                    problems.add(0, "world", "expected '" + kind + "', like the name of the file");
                }

                replace_groups(root, "logic", out_world.logic, problems);
                replace_groups(root, "tick", out_world.tick, problems);
                replace_groups(root, "frame", out_world.frame, problems);
                return problems.empty();
            }

            /** @brief Return the relative paths of all YAML files that a folder has in the project or the engine. */
            [[nodiscard]] std::set<std::string> find_all(const std::string& folder) const {
                std::set<std::string> paths;
                for (const std::string root : ROOTS) {
                    for (const std::string& path : find_files(m_files, root + folder, "yaml")) {
                        paths.insert(path.substr(root.size()));
                    }
                }

                return paths;
            }

            /** @brief Return the problems of all files so far. */
            [[nodiscard]] std::vector<Diagnostics> take_problems() {
                std::erase_if(m_problems, [](const Diagnostics& problems) { return problems.empty(); });
                return std::exchange(m_problems, {});
            }

        private:
            struct Group {
                std::string     path;
                GroupFileSource file;
            };

            void read_groups() {
                std::set<std::string> replaced; ///< Names of the files that the project supplies.
                for (const std::string& path : find_files(m_files, std::string(ROOTS[0]) + GROUPS_FOLDER, "yaml")) {
                    add_group(path, {});
                    replaced.emplace(io::get_file_name(path));
                }

                const auto add_folder = [&](const std::string& folder, const std::string& plugin) {
                    for (const std::string& path : find_files(m_files, folder, "yaml")) {
                        if (!replaced.contains(std::string(io::get_file_name(path)))) {
                            add_group(path, plugin);
                        }
                    }
                };
                add_folder(std::string(ROOTS[1]) + GROUPS_FOLDER, {});

                for (const char* const domain : {"runtime", "dev", "editor"}) {
                    const std::string        folder = std::string("engine:/plugins/") + domain;
                    std::vector<std::string> plugins;
                    // The file system reports failures other than absence.
                    static_cast<void>(m_files.enumerate(folder, [&](const io::FolderEntry& entry) {
                        if (entry.info.type == io::FileType::Folder) {
                            plugins.emplace_back(entry.name);
                        }
                    }));
                    std::ranges::sort(plugins);
                    for (const std::string& plugin : plugins) {
                        add_folder(folder + "/" + plugin + "/" + GROUPS_FOLDER, plugin);
                    }
                }
            }

            void add_group(const std::string& path, const std::string& plugin) {
                Group              group{.path = path, .file = {}};
                yaml::Node         root;
                const bool         is_read  = parse(path, ObjectView(group.file), root);
                Diagnostics&       problems = m_problems.back();
                const std::string& name     = group.file.group;
                if (is_read && !plugin.empty() && name != plugin && !name.starts_with(plugin + ".")) {
                    problems.add(0, "group", "the name must start with '" + plugin + ".'");
                }

                if (const Group* const other = find_group(name)) {
                    problems.add(0, "group", "'" + name + "' already exists in '" + other->path + "'");
                }

                for (usize i = 0; i < group.file.systems.size(); ++i) {
                    if (!group.file.systems[i].group.empty()) {
                        const std::string position = "systems[" + std::to_string(i) + "]";
                        problems.add(get_line(root, "systems", i), position, "a group cannot contain a group");
                    }
                }

                check_entries(root, "systems", group.file.systems, problems);
                // Broken groups still exist, so their users report no further problem.
                if (!name.empty()) {
                    m_groups.push_back(std::move(group));
                }
            }

            [[nodiscard]] const Group* find_group(const std::string& name) const {
                const auto found = std::ranges::find(m_groups, name, [](const Group& group) -> const std::string& {
                    return group.file.group;
                });
                return found == m_groups.end() ? nullptr : &*found;
            }

            static void check_entries(
                const yaml::Node&                   root,
                const std::string&                  list,
                const std::vector<ListEntrySource>& entries,
                Diagnostics&                        problems
            ) {
                for (usize i = 0; i < entries.size(); ++i) {
                    const std::string position = list + "[" + std::to_string(i) + "]";
                    if (entries[i].name.empty() == entries[i].group.empty()) {
                        problems.add(get_line(root, list, i), position, "expected either a system or a group");
                    } else if (!entries[i].group.empty() && (entries[i].parallel.present || entries[i].grain.present)) {
                        problems.add(get_line(root, list, i), position, "only systems accept 'parallel' and 'grain'");
                    }
                }
            }

            void replace_groups(
                const yaml::Node&             root,
                const std::string&            list,
                std::vector<ListEntrySource>& inout_entries,
                Diagnostics&                  problems
            ) const {
                check_entries(root, list, inout_entries, problems);
                std::vector<ListEntrySource> result;
                for (usize i = 0; i < inout_entries.size(); ++i) {
                    const ListEntrySource& entry = inout_entries[i];
                    if (entry.group.empty()) {
                        result.push_back(entry);
                    } else if (const Group* const group = find_group(entry.group)) {
                        result.insert(result.end(), group->file.systems.begin(), group->file.systems.end());
                    } else {
                        const std::string position = list + "[" + std::to_string(i) + "]";
                        problems.add(get_line(root, list, i), position, "unknown group '" + entry.group + "'");
                    }
                }

                inout_entries = std::move(result);
            }

            /** @brief Read a file of the project, or of the engine if the project has none. */
            [[nodiscard]] bool read_file(const std::string& path, ObjectView object, yaml::Node& out_root) {
                for (const std::string root : ROOTS) {
                    if (m_files.get_info(root + path)) {
                        return parse(root + path, object, out_root);
                    }
                }

                m_problems.push_back({.file = path, .items = {}});
                m_problems.back().add(0, {}, "the file exists neither in the project nor in the engine");
                return false;
            }

            /** @brief Parse a file and add an entry for its problems, which callers can extend. */
            [[nodiscard]] bool parse(const std::string& path, ObjectView object, yaml::Node& out_root) {
                m_problems.push_back({.file = path, .items = {}});
                Diagnostics&              problems = m_problems.back();
                const Result<std::string> text     = read_text(m_files, path);
                if (!text) {
                    problems.add(0, {}, "cannot read the file");
                    return false;
                }

                const yaml::Error error = yaml::parse(path, text.value(), out_root);
                if (!error.message.empty()) {
                    problems.add(error.line, {}, error.message);
                    return false;
                }

                // An entry without options is only a name.
                for (yaml::Node& list : out_root.children) {
                    if (list.kind != yaml::Kind::List) {
                        continue;
                    }

                    for (yaml::Node& entry : list.children) {
                        if (entry.kind == yaml::Kind::Scalar) {
                            yaml::Node name = entry;
                            name.key        = "name";
                            entry.kind      = yaml::Kind::Map;
                            entry.value.clear();
                            entry.children.push_back(std::move(name));
                        }
                    }
                }

                return serialization_tools::read_fields(
                    out_root,
                    {},
                    object,
                    serialization_tools::ReadMode::Replace,
                    problems
                );
            }

        private:
            io::FileSystem&          m_files;
            std::vector<Group>       m_groups;
            std::vector<Diagnostics> m_problems;
        };

        template<typename To, typename From>
        [[nodiscard]] Optional<To> to_optional(const schema::Optional<From>& value) {
            return value.present ? Optional<To>(static_cast<To>(value.value)) : Optional<To>();
        }

    } // namespace

    struct YamlRuntimeLoader::State {
        FrameFileSource                       frame;
        std::vector<WorldFileSource>          worlds;
        std::vector<std::vector<StringView>>  dependencies;
        std::vector<jobs::JobNodeDesc>        jobs;
        std::vector<ecs::SystemEntry>         entries;
        std::vector<ecs::WorldDefinitionDesc> definitions;
    };

    YamlRuntimeLoader::YamlRuntimeLoader() noexcept = default;
    YamlRuntimeLoader::~YamlRuntimeLoader()         = default;

    Result<runtime::RuntimeFiles>
    YamlRuntimeLoader::load(io::FileSystem& files, Allocator&, const runtime::RuntimeFileNames& names) {
        m_state                 = std::make_unique<State>();
        State&            state = *m_state;
        RuntimeFileReader reader(files);
        if (!reader.read_frame(std::string(names.frame), state.frame)) {
            state.frame.jobs.clear();
        }

        for (const StringView kind : names.worlds) {
            WorldFileSource world;
            if (reader.read_world(std::string(kind), world)) {
                state.worlds.push_back(std::move(world));
            }
        }

        const std::vector<Diagnostics> problems = reader.take_problems();
        std::ranges::for_each(problems, report);

        // The lists must not grow later, because descriptions refer to them.
        for (const runtime::FrameJobSource& job : state.frame.jobs) {
            state.dependencies.emplace_back(job.after.begin(), job.after.end());
        }

        for (usize i = 0; i < state.frame.jobs.size(); ++i) {
            const runtime::FrameJobSource& job = state.frame.jobs[i];
            state.jobs.push_back({
                .name     = job.name,
                .after    = state.dependencies[i],
                .grain    = to_optional<u32>(job.grain),
                .priority = to_optional<jobs::Priority>(job.priority),
            });
        }

        usize entry_count = 0;
        for (const WorldFileSource& world : state.worlds) {
            entry_count += world.logic.size() + world.tick.size() + world.frame.size();
        }

        state.entries.reserve(entry_count);
        const auto add_list = [&](const std::vector<ListEntrySource>& list) {
            const usize first = state.entries.size();
            for (const ListEntrySource& entry : list) {
                state.entries.push_back({
                    .name     = entry.name,
                    .parallel = to_optional<ecs::Parallel>(entry.parallel),
                    .grain    = to_optional<u32>(entry.grain),
                });
            }

            return Span<const ecs::SystemEntry>(state.entries).subspan(first);
        };
        for (const WorldFileSource& world : state.worlds) {
            state.definitions.push_back({
                .name  = world.world,
                .logic = add_list(world.logic),
                .tick  = add_list(world.tick),
                .frame = add_list(world.frame),
            });
        }

        return runtime::RuntimeFiles{
            .frame      = {.name = state.frame.graph, .nodes = state.jobs},
            .worlds     = state.definitions,
            .has_errors = !problems.empty(),
        };
    }

    void YamlRuntimeLoader::release() {
        m_state.reset();
    }

    bool
    cook_runtime_files(io::FileSystem& files, std::vector<byte>& out_file, std::vector<Diagnostics>& out_problems) {
        RuntimeFileReader          reader(files);
        runtime::RuntimeDataSource data;
        for (const std::string& path : reader.find_all("frame")) {
            runtime::FrameDataSource frame{.path = path, .file = {}};
            if (reader.read_frame(path, frame.file)) {
                data.frames.push_back(std::move(frame));
            }
        }

        for (const std::string& path : reader.find_all(WORLDS_FOLDER)) {
            WorldFileSource world;
            if (reader.read_world(get_kind(path), world)) {
                data.worlds.push_back(std::move(world));
            }
        }

        out_problems = reader.take_problems();
        if (!out_problems.empty()) {
            return false;
        }

        Diagnostics       problems;
        std::vector<byte> block;
        if (serialization_tools::cook_object(ObjectView(data), {}, block, problems)) {
            out_file.resize(serialization::get_cooked_file_size(block));
            if (serialization::write_cooked_file(block, out_file)) {
                return true;
            }

            problems.add(0, {}, "the cooked files are too large");
        }

        out_problems.push_back(std::move(problems));
        return false;
    }

} // namespace wmoge::project
