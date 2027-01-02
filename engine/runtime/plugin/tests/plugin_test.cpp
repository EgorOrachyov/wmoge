// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/platform/system_paths.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_manager.hpp>

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wmoge {

    /** @brief Contracts of the test plugins. The test only shares their names, like an application without headers. */
    struct TypeLog {
        u32 count = 0;
    };

    struct Missing {};

    template<>
    struct di::ServiceTraits<TypeLog> {
        static constexpr StringView NAME = "test_base.type_log";
    };

    template<>
    struct di::ServiceTraits<Missing> {
        static constexpr StringView NAME = "test.missing";
    };

} // namespace wmoge

namespace wmoge::plugin {

    namespace {

        class TextSink final : public LogSink {
        public:
            void write(const LogMessage& message) noexcept override {
                if (message.level == LogLevel::Error) {
                    text.append(message.text).push_back('\n');
                }
            }

            std::string text;
        };

        std::string g_calls; ///< Names of the registration functions in the order of their calls.

        Status register_a(PluginContext&) {
            g_calls += "a ";
            return StatusCode::Ok;
        }

        Status register_b(PluginContext&) {
            g_calls += "b ";
            return StatusCode::Ok;
        }

        Status fail(PluginContext&) {
            g_calls += "fail ";
            return StatusCode::OutOfMemory;
        }

        template<const PluginDesc& DESC>
        const PluginDesc* get_desc() noexcept {
            g_calls += std::string("load_") + (DESC.name ? DESC.name : "none") + " ";
            return &DESC;
        }

        constexpr PluginDesc A{.name = "a", .register_types = &register_a, .register_services = &register_a};
        constexpr PluginDesc B{.name = "b", .register_types = &register_b, .register_services = &register_b};
        constexpr PluginDesc C{.name = "c"};
        constexpr PluginDesc D{.name = "d"};
        constexpr PluginDesc FAILING{.name = "failing", .register_types = &fail, .register_services = &fail};
        constexpr PluginDesc NEWER{.layout_version = PLUGIN_LAYOUT_VERSION + 1, .build_id = nullptr, .name = "newer"};
        constexpr PluginDesc OUTDATED{.build_id = "gcc-1.0", .name = "outdated"};
        constexpr PluginDesc NAMELESS{};

        using Names = std::vector<StringView>;

        class PluginTest : public testing::Test {
        protected:
            void SetUp() override {
                m_sequence = memory::get_allocation_sequence();
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                ASSERT_TRUE(m_services.initialize({}));
                g_calls.clear();
            }

            void TearDown() override {
                log::shutdown();
                m_manager.reset();
                m_services.release();
                EXPECT_EQ(memory::report_leaks_since(m_sequence), 0u);
            }

            Status load(const std::vector<AvailablePlugin>& available, const Names& selected) {
                m_manager.emplace(m_allocator);
                m_sink.text.clear();
                const Status status = m_manager->load({.available = available, .selected = selected});
                log::flush();
                return status;
            }

            [[nodiscard]] std::string get_order() const {
                std::string order;
                for (const PluginDesc* const plugin : m_manager->plugins()) {
                    order.append(plugin->name).push_back(' ');
                }

                return order;
            }

            [[nodiscard]] bool has_log(StringView text) {
                log::flush();
                return m_sink.text.find(text) != std::string::npos;
            }

        protected:
            SystemAllocator              m_allocator;
            TextSink                     m_sink;
            std::optional<PluginManager> m_manager;
            di::ServiceRegistry          m_services{m_allocator};
            PluginContext                m_context{m_services};
            u64                          m_sequence = 0;

            const Names NEEDS_A{"a"};
            const Names NEEDS_B{"b"};
            const Names NEEDS_C_B{"c", "b"};
        };

        TEST_F(PluginTest, SortsDependenciesBeforeDependents) {
            const std::vector<AvailablePlugin> available = {
                {.name = "d", .entry = &get_desc<D>, .dependencies = NEEDS_C_B},
                {.name = "a", .entry = &get_desc<A>},
                {.name = "b", .entry = &get_desc<B>, .dependencies = NEEDS_A},
                {.name = "c", .entry = &get_desc<C>, .dependencies = NEEDS_A},
            };
            ASSERT_TRUE(load(available, {"d"}));
            EXPECT_EQ(get_order(), "a c b d ");
            EXPECT_EQ(g_calls, "load_a load_c load_b load_d ");
            ASSERT_TRUE(load(available, {"b", "a", "c"}));
            EXPECT_EQ(get_order(), "a b c ");
            ASSERT_TRUE(load(available, {"c", "b"}));
            EXPECT_EQ(get_order(), "a c b ");
            ASSERT_TRUE(load(available, {}));
            EXPECT_EQ(get_order(), "");

            ASSERT_TRUE(load(available, {"b"}));
            g_calls.clear();
            EXPECT_TRUE(m_manager->register_types(m_context));
            EXPECT_TRUE(m_manager->register_services(m_context));
            EXPECT_EQ(g_calls, "a b a b ");
            EXPECT_EQ(m_sink.text, "");
        }

        TEST_F(PluginTest, ReportsAllResolutionProblems) {
            const Names                        self{"a", "unknown"};
            const std::vector<AvailablePlugin> available = {
                {.name = "a", .entry = &get_desc<A>, .dependencies = NEEDS_B},
                {.name = "b", .entry = &get_desc<B>, .dependencies = self},
                {.name = "c", .path = "first"},
                {.name = "c", .path = "second"},
                {.name = "Bad-Name"},
            };
            EXPECT_EQ(load(available, {"a", "missing", "a"}).get_code(), StatusCode::InvalidArgument);
            EXPECT_TRUE(has_log("Plugin 'c' exists twice, in 'first' and 'second'"));
            EXPECT_TRUE(has_log("Plugin 'Bad-Name' has an invalid name"));
            EXPECT_TRUE(has_log("Plugin 'a' is selected twice"));
            EXPECT_TRUE(has_log("Plugin 'a' depends on itself, needed by b, needed by a\n"));
            EXPECT_TRUE(has_log("Unknown plugin 'unknown', needed by b, needed by a\n"));
            EXPECT_TRUE(has_log("Unknown plugin 'missing', selected by the application"));
            EXPECT_EQ(g_calls, "");
            EXPECT_EQ(load({}, {"a"}).get_code(), StatusCode::NotFound);
        }

        TEST_F(PluginTest, ChecksEachPluginBeforeItsDependents) {
            const auto fails = [&](PluginEntry entry, StringView name, StatusCode code, StringView message) {
                const Names dependency{name};
                g_calls.clear();
                EXPECT_EQ(
                    load({{.name = name, .entry = entry}, {"a", &get_desc<A>, {}, dependency}}, {"a"}).get_code(),
                    code
                );
                EXPECT_TRUE(has_log(message)) << m_sink.text;
                EXPECT_TRUE(has_log("needed by a"));
                EXPECT_EQ(g_calls.find("load_a "), std::string::npos);
                EXPECT_TRUE(m_manager->plugins().empty());
            };
            fails(&get_desc<NEWER>, "newer", StatusCode::VersionMismatch, "has layout version 2, expected 1");
            fails(
                &get_desc<OUTDATED>,
                "outdated",
                StatusCode::VersionMismatch,
                "Plugin 'outdated' was built with 'gcc-1.0', expected '" WG_BUILD_ID "'"
            );
            fails(&get_desc<B>, "other", StatusCode::InvalidArgument, "Plugin 'other' calls itself 'b'");
            fails(&get_desc<NAMELESS>, "nameless", StatusCode::InvalidArgument, "calls itself 'none'");
            fails(
                []() noexcept -> const PluginDesc* { return nullptr; },
                "empty",
                StatusCode::InvalidArgument,
                "'empty'"
            );
        }

        TEST_F(PluginTest, StopsAtFailingRegistration) {
            const Names needs{"failing"};
            ASSERT_TRUE(
                load({{.name = "failing", .entry = &get_desc<FAILING>}, {"a", &get_desc<A>, {}, needs}}, {"a"})
            );
            g_calls.clear();
            EXPECT_EQ(m_manager->register_types(m_context).get_code(), StatusCode::OutOfMemory);
            EXPECT_EQ(m_manager->register_services(m_context).get_code(), StatusCode::OutOfMemory);
            EXPECT_EQ(g_calls, "fail fail ");
            EXPECT_TRUE(has_log("Plugin 'failing' cannot register its types"));
            EXPECT_TRUE(has_log("Plugin 'failing' cannot register its services"));
        }

        TEST_F(PluginTest, OffersObjects) {
            TypeLog types;
            EXPECT_EQ(m_context.find<TypeLog>(), nullptr);
            m_context.offer(types);
            EXPECT_EQ(m_context.find<TypeLog>(), &types);
            EXPECT_EQ(m_context.find<Missing>(), nullptr);
            EXPECT_EQ(&m_context.services(), &m_services);
            EXPECT_DEATH(m_context.offer(types), "");
        }

        /** @brief Runs the real test plugins, linked or loaded from two folders depending on the build. */
        class PluginLibraryTest : public PluginTest {
        protected:
            void SetUp() override {
                PluginTest::SetUp();
                char       buffer[1024];
                const auto folder = platform::get_known_path(platform::KnownFolder::Executable, buffer);
                ASSERT_TRUE(folder);
                m_folder = std::string(folder.value());
                m_paths.reserve(get_plugin_table().size());
                for (AvailablePlugin plugin : get_plugin_table()) {
                    EXPECT_NE(plugin.entry != nullptr, !plugin.path.empty());
                    if (!plugin.entry) {
                        plugin.path = m_paths.emplace_back(m_folder + "/" + std::string(plugin.path));
                    }

                    m_available.push_back(plugin);
                }
            }

        protected:
            std::string                  m_folder;
            std::vector<std::string>     m_paths;
            std::vector<AvailablePlugin> m_available;
        };

        TEST_F(PluginLibraryTest, RunsLinkedOrLoadedPlugins) {
            ASSERT_TRUE(load(m_available, {"test_feature"})) << m_sink.text;
            EXPECT_EQ(get_order(), "test_base test_feature ");

            EXPECT_EQ(m_manager->register_types(m_context).get_code(), StatusCode::NotFound);
            TypeLog types;
            m_context.offer(types);
            EXPECT_TRUE(m_manager->register_types(m_context));
            EXPECT_EQ(types.count, 1u);

            EXPECT_TRUE(m_manager->register_services(m_context));
            m_manager.reset();
            di::ServiceContainer container(m_allocator);
            ASSERT_TRUE(container.construct(m_services));
            di::ServiceLifecycle lifecycle(m_allocator);
            EXPECT_TRUE(lifecycle.initialize(m_services, container));
        }

        TEST_F(PluginLibraryTest, RejectsOutdatedPlugins) {
            const Names needs{"test_outdated"};
            m_available.push_back({.name = "a", .entry = &get_desc<A>, .dependencies = needs});
            EXPECT_EQ(load(m_available, {"a"}).get_code(), StatusCode::VersionMismatch);
            EXPECT_TRUE(has_log("was built with 'older engine', expected '" WG_BUILD_ID "'"));
            EXPECT_EQ(g_calls, "");
        }

        TEST_F(PluginLibraryTest, ReportsUnusableLibraries) {
            const std::string missing = m_folder + "/plugins/missing.library";
            EXPECT_EQ(load({{.name = "a", .path = missing}}, {"a"}).get_code(), StatusCode::NotFound);
            EXPECT_TRUE(has_log(missing));
            EXPECT_EQ(load({{.name = "a"}}, {"a"}).get_code(), StatusCode::InvalidArgument);
            if (!m_paths.empty()) {
                EXPECT_EQ(load({{.name = "a", .path = m_paths[0]}}, {"a"}).get_code(), StatusCode::InvalidArgument);
                EXPECT_TRUE(has_log("does not export 'wmoge_plugin_a'"));
            }
        }

    } // namespace

} // namespace wmoge::plugin
