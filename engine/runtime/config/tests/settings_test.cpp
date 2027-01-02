// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/settings.hpp>
#include <wmoge/config_test/options.generated.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/memory/allocation_tracker.hpp>
#include <wmoge/core/panic.hpp>

#include "io_test_utils.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <string>

namespace wmoge::config {

    namespace {

        using fixture::Quality;
        using fixture::RenderOptions;
        using fixture::WindowOptions;

        class SettingsTest : public testing::Test {
        protected:
            void SetUp() override {
                ASSERT_TRUE(log::initialize({m_allocator, m_sink}));
                ASSERT_TRUE(schema::register_config_test(m_types));
                m_types.freeze();
                ASSERT_TRUE(m_settings.initialize(m_types));
            }

            void TearDown() override { log::shutdown(); }

            [[nodiscard]] const RenderOptions& render() const { return m_settings.get<RenderOptions>(); }

            /** @brief Return the messages since the last call. */
            [[nodiscard]] std::string take_log() {
                log::flush();
                return std::exchange(m_sink.text, {});
            }

            /** @brief Check the only message since the last call. Shipping leaves out warnings. */
            void expect_warning(StringView text, [[maybe_unused]] StringView start = {}) {
                const std::string log = take_log();
#if WG_ENABLE_NON_RETAIL
                EXPECT_TRUE(log.starts_with(start)) << log;
                EXPECT_NE(log.find(text), std::string::npos) << log;
#else
                EXPECT_EQ(log, "") << text;
#endif
            }

        protected:
            SystemAllocator      m_allocator;
            io::test::TextSink   m_sink;
            const schema::Type*  m_storage[8]{};
            schema::TypeRegistry m_types{m_storage};
            Settings             m_settings{m_allocator};
        };

        TEST_F(SettingsTest, StartsWithDefaults) {
            EXPECT_EQ(render().quality, Quality::High);
            EXPECT_TRUE(render().vsync);
            EXPECT_EQ(render().scale, 1.0f);
            EXPECT_EQ(render().max_lights, 4096u);
            EXPECT_EQ(render().mask, std::numeric_limits<u64>::max());
            EXPECT_EQ(m_settings.get<WindowOptions>().title.view(), "Demo");
        }

        TEST_F(SettingsTest, WorksWithoutSettingsTypes) {
            const schema::TypeRegistry empty{Span<const schema::Type*>{}};
            Settings                   settings(m_allocator);
            EXPECT_TRUE(settings.initialize(empty));
            settings.apply(Layer::Game, "a.b = 1", "game.cfg");
            expect_warning("unknown setting 'a.b'");
        }

        TEST_F(SettingsTest, ParsesEveryTypeAndLineForm) {
            const u64 sequence = memory::get_allocation_sequence();
            m_settings.apply(
                Layer::Game,
                "\xef\xbb\xbf# comment\r\n"
                "\n"
                "  \t \r\n"
                "render.quality=Low\r\n"
                "\t render.vsync \t = false  \n"
                "render.scale = 0.75\n"
                "render.gamma = 1e-1\n"
                "render.seed = -9223372036854775808\n"
                "render.mask = 0\n"
                "render.max_lights = 1\n"
                "render.max_lights = 2\n"
                "window.main.title = a = \xc3\xa9 # b\n"
                "window.main.player_name =",
                "game.cfg"
            );
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
            EXPECT_EQ(take_log(), "");
            EXPECT_EQ(render().quality, Quality::Low);
            EXPECT_FALSE(render().vsync);
            EXPECT_EQ(render().scale, 0.75f);
            EXPECT_EQ(render().gamma, 0.1);
            EXPECT_EQ(render().seed, std::numeric_limits<i64>::min());
            EXPECT_EQ(render().mask, 0u);
            EXPECT_EQ(render().max_lights, 2u);
            EXPECT_EQ(m_settings.get<WindowOptions>().title.view(), "a = \xc3\xa9 # b");
            EXPECT_TRUE(m_settings.get<WindowOptions>().player_name.empty());
        }

        TEST_F(SettingsTest, BadLinesKeepTheEarlierValue) {
            const auto fails = [&](const std::string& line, StringView message) {
                m_settings.apply(Layer::Game, "\n" + line, "game.cfg");
                SCOPED_TRACE(line);
                expect_warning(message, "game.cfg:2: ");
            };
            fails("nonsense", "expected section.field = value");
            fails("= 1", "unknown setting");
            fails("vsync = false", "unknown setting 'vsync'");
            fails("render.VSync = false", "unknown setting 'render.VSync'");
            fails("other.vsync = false", "unknown setting");
            fails("render.vsync = 0", "'0' is not a valid value of 'render.vsync'");
            fails("render.vsync =", "not a valid value");
            fails("render.quality = 5", "not a valid value");
            fails("render.scale = 0.4", "not a valid value");
            fails("render.scale = 2.1", "not a valid value");
            fails("render.scale = nan", "not a valid value");
            fails("render.scale = 1,5", "not a valid value");
            fails("render.scale = 0x1", "not a valid value");
            fails("render.gamma = 1e999", "not a valid value");
            fails("render.max_lights = -1", "not a valid value");
            fails("render.max_lights = 4294967296", "not a valid value");
            fails("render.max_lights = 1.0", "not a valid value");
            fails("render.level = 101", "not a valid value");
            fails("render.level = -129", "not a valid value");
            fails("window.main.title = 12345678901234567", "not a valid value");
            fails("window.main.title = \xff", "not a valid value");
            fails("window.main.title = a\x01", "not a valid value");
            fails("window.main.player_name = 1234567890123", "not a valid value");

            const RenderOptions defaults;
            EXPECT_EQ(render().vsync, defaults.vsync);
            EXPECT_EQ(render().quality, defaults.quality);
            EXPECT_EQ(render().scale, defaults.scale);
            EXPECT_EQ(render().gamma, defaults.gamma);
            EXPECT_EQ(render().max_lights, defaults.max_lights);
            EXPECT_EQ(render().level, defaults.level);
            EXPECT_EQ(m_settings.get<WindowOptions>().title.view(), "Demo");
        }

        TEST_F(SettingsTest, LaterLayersReplaceSingleFields) {
            m_settings.apply(Layer::Game, "render.scale = 0.5\nrender.seed = 1\nrender.max_lights = 10", "game.cfg");
            m_settings.apply(Layer::Player, "render.scale = 0.75\nrender.max_lights = 20", "user.cfg");
            expect_warning("user.cfg:2: 'render.max_lights' cannot be set here\n");
            EXPECT_EQ(render().scale, 0.75f);
            EXPECT_EQ(render().seed, 1);
            EXPECT_EQ(render().max_lights, 10u);

            const StringView arguments[] =
                {"game", "--set", "render.seed=2", "render.seed=9", "--set", "render.max_lights = 30", "--set"};
            m_settings.apply_command_line(arguments);
            EXPECT_EQ(render().scale, 0.75f);
            EXPECT_EQ(render().seed, 2);
#if WG_ENABLE_NON_RETAIL
            EXPECT_EQ(render().max_lights, 30u);
            EXPECT_EQ(take_log(), "command line: --set needs an argument such as render.vsync=false\n");
#else
            EXPECT_EQ(render().max_lights, 10u);
#endif
        }

        TEST_F(SettingsTest, IgnoresOversizedFiles) {
            std::string text = "render.vsync = false\n";
            text.resize(MAX_SETTINGS_FILE_SIZE, '\n');
            m_settings.apply(Layer::Game, text + "\n", "game.cfg");
            EXPECT_TRUE(render().vsync);
            EXPECT_NE(take_log().find("game.cfg: ignored"), std::string::npos);
            m_settings.apply(Layer::Game, text, "game.cfg");
            EXPECT_FALSE(render().vsync);
        }

        TEST_F(SettingsTest, SurvivesDamagedFiles) {
            std::string text;
            u32         value = 1;
            for (usize i = 0; i < 4096; ++i) {
                value = value * 1'664'525 + 1'013'904'223;
                text += static_cast<char>(value >> 24);
            }

            m_settings.apply(Layer::Game, text, "game.cfg");
            m_settings.apply(Layer::Game, StringView("render.vsync = \0", 16), "game.cfg");
            EXPECT_TRUE(render().vsync);
        }

        TEST_F(SettingsTest, RejectsDuplicateSections) {
            schema::Type duplicate = schema::type_of<RenderOptions>();
            duplicate.id           = StringId::from_string("other.RenderOptions");
            const schema::Type*  storage[8]{};
            schema::TypeRegistry types{storage};
            ASSERT_TRUE(schema::register_config_test(types));
            EXPECT_EQ(types.add({&duplicate, 1}).get_code(), StatusCode::InvalidArgument);
        }

        TEST_F(SettingsTest, UnregisteredTypesAreFatal) {
            const schema::TypeRegistry empty{Span<const schema::Type*>{}};
            Settings                   settings(m_allocator);
            ASSERT_TRUE(settings.initialize(empty));
            EXPECT_DEATH(static_cast<void>(settings.get<RenderOptions>()), "");
        }

#if WG_ENABLE_NON_RETAIL
        TEST_F(SettingsTest, ChangesLiveFieldsUntilTheProgramEnds) {
            m_settings.apply(Layer::Game, "render.scale = 0.75", "game.cfg");
            const RenderOptions& options = render();
            usize                section = 0;
            while (m_settings.get_section(section).section != "render") {
                ++section;
            }

            const auto find = [&](StringView name) -> const schema::Setting& {
                for (const schema::Setting& field : m_settings.get_section(section).fields) {
                    if (field.name == name) {
                        return field;
                    }
                }

                WG_UNREACHABLE("Unknown field");
            };
            char             buffer[512];
            const Span<char> text     = buffer;
            const u64        sequence = memory::get_allocation_sequence();
            ASSERT_LE(m_settings.get_max_live_text_size(), sizeof(buffer));
            EXPECT_EQ(m_settings.format_live_changes(text), "");

            EXPECT_TRUE(m_settings.change_live(section, find("scale"), "1.5"));
            EXPECT_TRUE(m_settings.change_live(section, find("quality"), "Low"));
            EXPECT_TRUE(m_settings.change_live(section, find("level"), "-100"));
            EXPECT_EQ(options.scale, 1.5f);
            EXPECT_EQ(options.quality, Quality::Low);
            EXPECT_EQ(*static_cast<const i8*>(m_settings.get_value(section, find("level"))), -100);
            EXPECT_EQ(m_settings.format_value(section, find("quality"), text), "Low");
            f32 minimum = 0.0f;
            f32 maximum = 0.0f;
            Settings::get_limits(find("scale"), &minimum, &maximum);
            EXPECT_EQ(minimum, 0.5f);
            EXPECT_EQ(maximum, 2.0f);
            EXPECT_EQ(m_settings.change_live(section, find("scale"), "2.5"), StatusCode::InvalidArgument);
            EXPECT_EQ(m_settings.change_live(section, find("vsync"), "false"), StatusCode::InvalidArgument);
            EXPECT_EQ(
                m_settings.format_live_changes(text),
                "render.quality = Low\nrender.scale = 1.5\nrender.level = -100\n"
            );

            EXPECT_TRUE(m_settings.change_live(section, find("scale"), "0.75"));
            EXPECT_EQ(m_settings.format_live_changes(text), "render.quality = Low\nrender.level = -100\n");
            EXPECT_EQ(memory::get_allocation_sequence(), sequence);
        }
#endif

    } // namespace

} // namespace wmoge::config
