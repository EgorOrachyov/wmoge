// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/debug_draw/debug_draw.hpp>
#include <wmoge/ecs/registry.hpp>
#include <wmoge/ecs/world_definition.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/project/input_loader.hpp>
#include <wmoge/project/plugin_file.hpp>
#include <wmoge/project/project_file.hpp>
#include <wmoge/project/project_loader.hpp>
#include <wmoge/project/runtime_loader.hpp>
#include <wmoge/simulation/simulation_systems.hpp>
#include <wmoge/world/world_systems.hpp>

#include <gtest/gtest.h>

namespace wmoge::project {

    namespace {

        using serialization_tools::Diagnostics;

        TEST(PluginFileTest, ReadsAllFields) {
            PluginFileSource plugin;
            Diagnostics      diagnostics;
            ASSERT_TRUE(parse_plugin_file(
                "inventory_dev.wgplugin",
                "type: wmoge.project.PluginFile\n"
                "version: 1\n"
                "data:\n"
                "  name: inventory_dev\n"
                "  version: 1.2.0\n"
                "  domain: Dev\n"
                "  platforms: [Windows, Linux]\n"
                "  dependencies: [inventory]\n"
                "  modules: [inventory_tools]\n"
                "  content_namespace: inventory\n",
                plugin,
                diagnostics
            )) << diagnostics.to_string();
            EXPECT_EQ(plugin.name, "inventory_dev");
            EXPECT_EQ(plugin.version, "1.2.0");
            EXPECT_EQ(to_string(plugin.domain), "dev");
            EXPECT_EQ(plugin.platforms, (std::vector{Platform::Windows, Platform::Linux}));
            EXPECT_EQ(plugin.dependencies, std::vector<std::string>{"inventory"});
            EXPECT_EQ(plugin.modules, std::vector<std::string>{"inventory_tools"});
            EXPECT_EQ(plugin.content_namespace, "inventory");
        }

        TEST(PluginFileTest, ReportsProblems) {
            const auto fails = [](const std::string& data) {
                PluginFileSource plugin;
                Diagnostics      diagnostics;
                EXPECT_FALSE(parse_plugin_file(
                    "a.wgplugin",
                    "type: wmoge.project.PluginFile\nversion: 1\n" + data,
                    plugin,
                    diagnostics
                ));
                return diagnostics.to_string();
            };
            EXPECT_NE(fails("data:\n  version: 1.0.0\n").find("name"), std::string::npos);
            EXPECT_NE(fails("data:\n  name: a\n  depends: [b]\n").find("a.wgplugin:5"), std::string::npos);
            EXPECT_FALSE(fails("data: [").empty());
        }

        const plugin::PluginDesc* get_linked_plugin() noexcept {
            return nullptr;
        }

        /** @brief Gives each test its own folder beside the executable for both roots. */
        class ProjectLoaderTest : public testing::Test {
        protected:
            void SetUp() override {
                char       buffer[1025];
                const auto executable = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(executable);
                const std::string folder = std::string(executable.value()) + "/wmoge_project_tests_data/"
                                           + testing::UnitTest::GetInstance()->current_test_info()->name();
                ASSERT_TRUE(m_files.initialize({}));
                for (const StringView name : {"engine", "project"}) {
                    ASSERT_TRUE(m_files.add_root({
                        .name              = name,
                        .folder            = folder + "/" + std::string(name),
                        .access            = io::RootAccess::ReadWrite,
                        .create_if_missing = true,
                    }));
                }

                // Files of an earlier run.
                static_cast<void>(m_files.remove_file("project:/second.wgame"));
            }

            void write(StringView path, StringView text) {
                ASSERT_TRUE(m_files.write_file(path, std::as_bytes(Span<const char>(text.data(), text.size()))));
            }

            void write_plugin(const std::string& domain, const std::string& name, const std::string& fields) {
                write(
                    "engine:/plugins/" + domain + "/" + name + ".wgplugin",
                    "type: wmoge.project.PluginFile\nversion: 1\ndata:\n  name: " + name + "\n" + fields
                );
            }

            io::FileSystem m_files;
        };

        constexpr StringView PROJECT = "type: wmoge.app.ProjectDesc\nversion: 1\ndata:\n"
                                       "  name: Night Shift\n  plugins: [second, linked]\n  renderers: [deferred]\n";

        TEST_F(ProjectLoaderTest, FindsPluginsOfThisPlatform) {
            write("project:/night_shift.wgame", PROJECT);
            write_plugin("runtime", "first", "");
            write_plugin("dev", "second", "  dependencies: [first]\n");
            write_plugin("runtime", "linked", "");
            write_plugin(
                "runtime",
                "foreign",
                WG_PLATFORM_WINDOWS ? "  platforms: [Linux]\n" : "  platforms: [Windows]\n"
            );
            write("engine:/plugins/runtime/broken.wgplugin", "data: [");

            const plugin::AvailablePlugin table[] = {
                {.name = "linked", .entry = &get_linked_plugin, .path = {}, .dependencies = {}},
                {.name = "first", .path = "ignored", .dependencies = {}},
            };
            YamlProjectLoader loader(table);
            const auto        project = loader.load(m_files);
            ASSERT_TRUE(project);
            EXPECT_EQ(project.value().name, "Night Shift");
            ASSERT_EQ(project.value().plugins.size(), 2u);
            EXPECT_EQ(project.value().plugins[0], "second");
            ASSERT_EQ(project.value().renderers.size(), 1u);
            EXPECT_EQ(project.value().renderers[0], "deferred");

            const auto available = project.value().available;
            ASSERT_EQ(available.size(), 3u);
            EXPECT_EQ(available[0].entry, &get_linked_plugin);
            EXPECT_EQ(available[1].name, "first");
            EXPECT_TRUE(available[1].path.starts_with("plugins/runtime/wmoge_plugin_first."));
            EXPECT_EQ(available[2].name, "second");
            EXPECT_TRUE(available[2].path.starts_with("plugins/dev/wmoge_plugin_second."));
            ASSERT_EQ(available[2].dependencies.size(), 1u);
            EXPECT_EQ(available[2].dependencies[0], "first");
        }

        TEST_F(ProjectLoaderTest, RequiresOneValidProjectFile) {
            static_cast<void>(m_files.remove_file("project:/first.wgame"));
            YamlProjectLoader loader;
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::NotFound);
            write("project:/first.wgame", "type: wmoge.app.ProjectDesc\nversion: 1\ndata:\n  plugins: []\n");
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::InvalidArgument);
            write("project:/first.wgame", PROJECT);
            EXPECT_TRUE(loader.load(m_files));
            write("project:/second.wgame", PROJECT);
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::InvalidArgument);
        }

        TEST_F(ProjectLoaderTest, ReadsTheCookedProject) {
            app::ProjectDescSource project;
            Diagnostics            diagnostics;
            std::vector<byte>      file;
            ASSERT_TRUE(parse_project_file("test.wgame", std::string(PROJECT), project, diagnostics));
            ASSERT_TRUE(cook_project(project, file, diagnostics)) << diagnostics.to_string();
            ASSERT_TRUE(m_files.write_file(app::CookedProjectLoader::PATH, file));

            app::CookedProjectLoader loader({});
            const auto               info = loader.load(m_files);
            ASSERT_TRUE(info);
            EXPECT_EQ(info.value().name, "Night Shift");
            ASSERT_EQ(info.value().plugins.size(), 2u);
            EXPECT_EQ(info.value().plugins[1], "linked");
            ASSERT_EQ(info.value().renderers.size(), 1u);
            EXPECT_EQ(info.value().renderers[0], "deferred");

            file.back() ^= byte{1};
            ASSERT_TRUE(m_files.write_file(app::CookedProjectLoader::PATH, file));
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::CorruptData);
            file.resize(app::CookedProjectLoader::MAX_FILE_SIZE + 1);
            ASSERT_TRUE(m_files.write_file(app::CookedProjectLoader::PATH, file));
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::OutOfCapacity);
            ASSERT_TRUE(m_files.remove_file(app::CookedProjectLoader::PATH));
            EXPECT_EQ(loader.load(m_files).status(), StatusCode::NotFound);
        }

        /** @brief Describe all values, so results of different loaders can be compared. */
        [[nodiscard]] std::string describe(const runtime::RuntimeFiles& files) {
            std::string text = std::string(files.frame.name) + ":";
            for (const jobs::JobNodeDesc& job : files.frame.nodes) {
                text += " " + std::string(job.name) + "(";
                for (const StringView after : job.after) {
                    text += std::string(after) + ",";
                }

                text += std::to_string(job.grain.value_or(0)) + "/";
                text += std::to_string(job.priority ? static_cast<int>(*job.priority) : -1) + ")";
            }

            for (const ecs::WorldDefinitionDesc& world : files.worlds) {
                text += "\n" + std::string(world.name);
                for (const auto& list : {world.logic, world.tick, world.frame}) {
                    text += " |";
                    for (const ecs::SystemEntry& entry : list) {
                        text += " " + std::string(entry.name);
                        text += entry.parallel ? "/" + std::to_string(static_cast<int>(*entry.parallel)) : "";
                        text += entry.grain ? "/" + std::to_string(*entry.grain) : "";
                    }
                }
            }

            return text;
        }

        class RuntimeLoaderTest : public ProjectLoaderTest {
        protected:
            void SetUp() override {
                ProjectLoaderTest::SetUp();
                write(
                    "engine:/runtime/frame.yaml",
                    "graph: frame\njobs:\n  - first\n  - { name: second, after: [first], grain: 4, priority: High }\n"
                );
                write("engine:/runtime/groups/begin.yaml", "group: wmoge.begin\nsystems: [read_input, sync]\n");
                write("engine:/runtime/groups/end.yaml", "group: wmoge.end\nsystems: [engine_end]\n");
                write("engine:/runtime/worlds/menu.yaml", "world: menu\nframe: [draw_menu]\n");
                write("engine:/runtime/worlds/game.yaml", "world: game\n");
                write("project:/runtime/groups/end.yaml", "group: wmoge.end\nsystems: [project_end]\n");
                write(
                    "engine:/plugins/runtime/mixer/runtime/groups/begin.yaml",
                    "group: mixer.mix\nsystems:\n  - { name: mix, parallel: Entities, grain: 8 }\n"
                );
                write(
                    "project:/runtime/worlds/game.yaml",
                    "world: game\n"
                    "logic:\n  - group: wmoge.begin\n  - think\n  - group: mixer.mix\n"
                    "tick: [step]\n"
                    "frame:\n  - group: wmoge.end\n"
                );
            }

            SystemAllocator m_allocator{0};
        };

        class TextSink final : public LogSink {
        public:
            void write(const LogMessage& message) noexcept override { text.append(message.text); }

            std::string text;
        };

        TEST(StandardRuntimeFiles, ListRegisteredSystems) {
            const u64       sequence = memory::get_allocation_sequence();
            SystemAllocator allocator(0);
            TextSink        sink;
            ASSERT_TRUE(log::initialize({allocator, sink}));
            {
                io::FileSystem files;
                ASSERT_TRUE(files.initialize({}));
                char       buffer[1'024];
                const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(folder.is_ok());
                ASSERT_TRUE(files.add_root({.name = "engine", .folder = folder.value()}));
                ASSERT_TRUE(files.add_root({.name = "project", .folder = folder.value()}));

                constexpr StringView NAMES[] = {"game", "headless", "edit", "preview"};
                YamlRuntimeLoader    loader;
                const auto           lists =
                    loader.load(files, allocator, {.frame = "runtime/frame_headless.yaml", .worlds = NAMES});
                ASSERT_TRUE(lists);
                EXPECT_FALSE(lists.value().has_errors);
                EXPECT_EQ(lists.value().worlds.size(), std::size(NAMES));
                ecs::Registry systems(allocator);
                world::register_types(systems);
                simulation::register_types(systems);
                systems.add_world_data<debug_draw::DebugDraw>();
                for (const ecs::WorldDefinitionDesc& world : lists.value().worlds) {
                    EXPECT_TRUE(ecs::create_definition(systems, world)) << world.name;
                }

                loader.release();
                const auto window_frame = loader.load(files, allocator, {.frame = "runtime/frame.yaml"});
                ASSERT_TRUE(window_frame);
                EXPECT_FALSE(window_frame.value().has_errors);
                loader.release();
                files.shutdown();
            }

            log::shutdown();
            EXPECT_EQ(sink.text, "");
            EXPECT_EQ(memory::report_leaks_since(sequence), 0u);
        }

        constexpr StringView KINDS[] = {"game", "menu"};

        TEST_F(RuntimeLoaderTest, ReadsTheSameListsFromYamlAndCookedFiles) {
            YamlRuntimeLoader yaml;
            const auto        files = yaml.load(m_files, m_allocator, {.worlds = KINDS});
            ASSERT_TRUE(files);
            EXPECT_FALSE(files.value().has_errors);
            const std::string expected = "frame: first(0/-1) second(first,4/0)\n"
                                         "game | read_input sync think mix/3/8 | step | project_end\n"
                                         "menu | | | draw_menu";
            EXPECT_EQ(describe(files.value()), expected);

            std::vector<byte>        file;
            std::vector<Diagnostics> problems;
            ASSERT_TRUE(cook_runtime_files(m_files, file, problems));
            ASSERT_TRUE(m_files.write_file(runtime::CookedRuntimeLoader::PATH, file));
            runtime::CookedRuntimeLoader cooked;
            for (u32 repeat = 0; repeat < 2; ++repeat) {
                const auto result = cooked.load(m_files, m_allocator, {.worlds = KINDS});
                ASSERT_TRUE(result);
                EXPECT_FALSE(result.value().has_errors);
                EXPECT_EQ(describe(result.value()), expected);
            }

            constexpr StringView UNKNOWN[] = {"menu", "editor"};
            const auto           partly    = cooked.load(m_files, m_allocator, {.frame = "none", .worlds = UNKNOWN});
            ASSERT_TRUE(partly);
            EXPECT_TRUE(partly.value().has_errors);
            EXPECT_EQ(partly.value().worlds.size(), 1u);
            file.back() ^= byte{1};
            ASSERT_TRUE(m_files.write_file(runtime::CookedRuntimeLoader::PATH, file));
            EXPECT_EQ(cooked.load(m_files, m_allocator, {}).status(), StatusCode::CorruptData);
        }

        TEST_F(RuntimeLoaderTest, ReportsAllProblems) {
            write("engine:/runtime/groups/nested.yaml", "group: nested\nsystems:\n  - group: wmoge.begin\n");
            write("engine:/runtime/groups/twice.yaml", "group: wmoge.begin\nsystems: [other]\n");
            write("engine:/plugins/runtime/mixer/runtime/groups/foreign.yaml", "group: wmoge.x\nsystems: [other]\n");
            write(
                "project:/runtime/worlds/broken.yaml",
                "world: other\nlogic:\n  - fine\n  - group: missing\n  - { group: nested, grain: 2 }\n  - {}\n"
            );
            write("project:/runtime/worlds/unknown.yaml", "world: unknown\nlogics: [a]\n");
            write("project:/runtime/worlds/text.yaml", "world: [");
            std::vector<byte>        file;
            std::vector<Diagnostics> problems;
            EXPECT_FALSE(cook_runtime_files(m_files, file, problems));
            std::string text;
            for (const Diagnostics& problem : problems) {
                text += problem.to_string();
            }

            for (const char* const part : {
                     "nested.yaml:3: error: systems[0]: a group cannot contain a group",
                     "twice.yaml: error: group: 'wmoge.begin' already exists in 'engine:/runtime/groups/begin.yaml'",
                     "foreign.yaml: error: group: the name must start with 'mixer.'",
                     "broken.yaml: error: world: expected 'broken'",
                     "broken.yaml:4: error: logic[1]: unknown group 'missing'",
                     "broken.yaml:5: error: logic[2]: only systems accept",
                     "broken.yaml:6: error: logic[3]: expected either a system or a group",
                     "unknown.yaml:2: error: logics",
                     "text.yaml",
                 }) {
                EXPECT_NE(text.find(part), std::string::npos) << part << "\n" << text;
            }

            constexpr StringView NAMES[] = {"broken", "none", "menu"};
            YamlRuntimeLoader    yaml;
            const auto           files = yaml.load(m_files, m_allocator, {.worlds = NAMES});
            ASSERT_TRUE(files);
            EXPECT_TRUE(files.value().has_errors);
            ASSERT_EQ(files.value().worlds.size(), 1u);
            EXPECT_EQ(files.value().worlds[0].name, "menu");
            for (const char* const path :
                 {"engine:/runtime/groups/nested.yaml",
                  "engine:/runtime/groups/twice.yaml",
                  "engine:/plugins/runtime/mixer/runtime/groups/foreign.yaml",
                  "project:/runtime/worlds/broken.yaml",
                  "project:/runtime/worlds/unknown.yaml",
                  "project:/runtime/worlds/text.yaml"}) {
                EXPECT_TRUE(m_files.remove_file(path));
            }
        }

        [[nodiscard]] std::string describe(const input::InputFiles& files) {
            std::string text;
            for (const input::ActionSetDesc& set : files.sets) {
                text += std::string(set.name) + (set.is_pass_through ? "*" : "");
                text += set.cursor ? "/" + std::to_string(static_cast<int>(*set.cursor)) : "";
                for (const input::ActionDesc& action : set.actions) {
                    text += " " + std::string(action.name) + "/" + std::to_string(static_cast<int>(action.kind));
                    text += action.mode == input::ButtonMode::Toggle ? "t" : "";
                    text += action.is_locked ? "l" : "";
                }

                text += "\n";
            }

            for (const input::LayoutDesc& layout : files.layouts) {
                text += std::string(layout.name) + (layout.device == input::DeviceKind::Gamepad ? "/pad" : "/keys");
                for (const input::LayoutBindingDesc& item : layout.bindings) {
                    const auto keys = input::to_text(item.slot.binding);
                    text += " " + std::to_string(item.action) + "=" + std::string(keys.view());
                    text += ":" + std::to_string(static_cast<int>(item.slot.trigger));
                    text += std::to_string(static_cast<int>(item.slot.direction));
                    text += item.slot.invert ? "i" : "";
                    text += item.slot.scale == 1.0f ? "" : std::to_string(static_cast<int>(item.slot.scale));
                    text += item.slot.dead_zone < 0.0f ? "" : "d";
                }

                text += "\n";
            }

            return text;
        }

        class InputLoaderTest : public ProjectLoaderTest {
        protected:
            void SetUp() override {
                ProjectLoaderTest::SetUp();
                write(
                    "project:/input/actions.yaml",
                    "sets:\n"
                    "  - name: gameplay\n"
                    "    cursor: Captured\n"
                    "    actions:\n"
                    "      - { name: move, kind: Axis2D }\n"
                    "      - { name: look, kind: Look }\n"
                    "      - { name: zoom, kind: Axis }\n"
                    "      - { name: aim, kind: Button, mode: Toggle }\n"
                    "      - { name: dodge }\n"
                    "  - name: debug\n"
                    "    pass_through: true\n"
                    "    actions:\n"
                    "      - { name: fly, locked: true }\n"
                );
                write(
                    "project:/input/layouts/keys.yaml",
                    "layout: keys\n"
                    "device: KeyboardMouse\n"
                    "gameplay:\n"
                    "  move: { up: W, down: S, left: A, right: D }\n"
                    "  look: MouseMotion\n"
                    "  zoom: { positive: E, negative: Shift+E }\n"
                    "  aim: [MouseRight, { key: Q, trigger: Hold }]\n"
                    "  dodge: { keys: [W, A, S], trigger: DoubleTap }\n"
                    "debug:\n"
                    "  fly: Ctrl+F\n"
                );
                write(
                    "project:/input/layouts/pad.yaml",
                    "layout: pad\n"
                    "device: Gamepad\n"
                    "gameplay:\n"
                    "  move: LeftStick\n"
                    "  look: { key: RightStick, scale: 2, invert: true, dead_zone: 0.2 }\n"
                    "  aim: LeftTrigger\n"
                );
                write(
                    "project:/input/layouts/pad_left.yaml",
                    "layout: pad_left\nbased_on: pad\ngameplay:\n  move: RightStick\n  look: LeftStick\n  aim: []\n"
                );
            }

            SystemAllocator m_allocator{0};
        };

        TEST_F(InputLoaderTest, ReadsTheSameActionsFromYamlAndCookedFiles) {
            const std::string expected = "gameplay/2 move/2 look/3 zoom/1 aim/0t dodge/0\n"
                                         "debug* fly/0l\n"
                                         "keys/keys 0=W:01 0=S:02 0=A:03 0=D:04 1=MouseMotion:00 2=E:01 2=Shift+E:02 "
                                         "3=MouseRight:00 3=Q:10 4=W:30 4=A:30 4=S:30 5=Ctrl+F:00\n"
                                         "pad/pad 0=LeftStick:00 1=RightStick:00i2d 3=LeftTrigger:00\n"
                                         "pad_left/pad 0=RightStick:00 1=LeftStick:00\n";
            YamlInputLoader   yaml;
            const auto        files = yaml.load(m_files, m_allocator);
            ASSERT_TRUE(files);
            EXPECT_FALSE(files.value().has_errors);
            EXPECT_EQ(describe(files.value()), expected);

            std::vector<byte>        file;
            std::vector<Diagnostics> problems;
            ASSERT_TRUE(cook_input_files(m_files, file, problems));
            ASSERT_TRUE(m_files.write_file(input::CookedInputLoader::PATH, file));
            input::CookedInputLoader cooked;
            const auto               result = cooked.load(m_files, m_allocator);
            ASSERT_TRUE(result);
            EXPECT_EQ(describe(result.value()), expected);
            file.back() ^= byte{1};
            ASSERT_TRUE(m_files.write_file(input::CookedInputLoader::PATH, file));
            EXPECT_EQ(cooked.load(m_files, m_allocator).status(), StatusCode::CorruptData);
        }

        TEST_F(InputLoaderTest, ReportsAllProblems) {
            write("project:/input/layouts/loop_a.yaml", "layout: loop_a\nbased_on: loop_b\n");
            write("project:/input/layouts/loop_b.yaml", "layout: loop_b\nbased_on: loop_a\n");
            write(
                "project:/input/layouts/broken.yaml",
                "layout: other\n"
                "device: Joystick\n"
                "driving:\n"
                "  brake: S\n"
                "gameplay:\n"
                "  jump: Space\n"
                "  move: { up: W, down: Banana }\n"
                "  look: MouseWheel\n"
                "  zoom: { up: E, down: Q }\n"
                "  aim: { trigger: Tap }\n"
                "  dodge: { key: F, triger: Tap }\n"
            );
            std::vector<byte>        file;
            std::vector<Diagnostics> problems;
            EXPECT_FALSE(cook_input_files(m_files, file, problems));
            std::string text;
            for (const Diagnostics& problem : problems) {
                text += problem.to_string();
            }

            for (const char* const part : {
                     "the layouts are based on each other",
                     "broken.yaml:1: error: layout: expected 'broken'",
                     "broken.yaml:2: error: device: expected KeyboardMouse or Gamepad",
                     "driving: unknown action set",
                     "broken.yaml:6: error: gameplay.jump: unknown action",
                     "gameplay.move: 'Banana' is not a key",
                     "gameplay.look: an action of this kind cannot use 'MouseWheel'",
                     "gameplay.zoom: only an Axis has 'positive'",
                     "gameplay.aim: the binding has no key",
                     "triger",
                 }) {
                EXPECT_NE(text.find(part), std::string::npos) << part << "\n" << text;
            }

            YamlInputLoader yaml;
            const auto      files = yaml.load(m_files, m_allocator);
            ASSERT_TRUE(files);
            EXPECT_TRUE(files.value().has_errors);
            for (const char* const name : {"loop_a", "loop_b", "broken"}) {
                EXPECT_TRUE(m_files.remove_file("project:/input/layouts/" + std::string(name) + ".yaml"));
            }

            // Problems between several actions are found when cooking, too.
            write(
                "project:/input/layouts/twice.yaml",
                "layout: twice\nbased_on: keys\ngameplay:\n  dodge: MouseRight\n"
            );
            problems.clear();
            EXPECT_FALSE(cook_input_files(m_files, file, problems));
            ASSERT_EQ(problems.size(), 1u);
            EXPECT_NE(problems[0].to_string().find("'MouseRight' fires both"), std::string::npos);
            EXPECT_TRUE(m_files.remove_file("project:/input/layouts/twice.yaml"));
        }

    } // namespace

} // namespace wmoge::project
