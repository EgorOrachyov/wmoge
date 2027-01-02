// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/app/application.hpp>
#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/config/settings_store.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/options/options_settings.generated.hpp>
#include <wmoge/platform/clock.hpp>
#include <wmoge/platform/command_line.hpp>
#include <wmoge/plugin/plugin_manager.hpp>
#include <wmoge/sample_mixer/mixer.hpp>

#if !WG_BUILD_SHIPPING
    #include <wmoge/project/project_loader.hpp>
#endif

#include <charconv>
#include <cstdio>

namespace {

    using namespace wmoge;

    constexpr StringView STORE_OPTION = "--store-volume";

    /** @brief Applies the volume chosen by the player to a service of a plugin and can store another one. */
    class OptionsSample final : public app::Application {
    public:
        Status register_types(schema::TypeRegistry& types) override { return schema::register_options(types); }

        Status register_services(app::ApplicationContext&, di::ServiceRegistry& services) override {
            services.require<config::SettingsStore>();
            services.require<sample_mixer::Mixer>();
            return StatusCode::Ok;
        }

        Status start(app::ApplicationContext& context, di::ServiceContainer& services) override {
            m_context = &context;
            m_store   = &services.get<config::SettingsStore>();
            m_mixer   = &services.get<sample_mixer::Mixer>();
            m_mixer->set_volume(context.settings().get<options::OptionsSettings>().volume);
            print("Started");
            return store_volume();
        }

        Result<app::Step> step() override {
            m_store->update();
            if (m_store->is_saving()) {
                platform::sleep_until(platform::Clock::now() + std::chrono::milliseconds(1));
                return app::Step::Continue;
            }

            const Status status = m_store->get_save_status();
            return status ? Result<app::Step>(app::Step::Exit) : Result<app::Step>(status);
        }

        void stop() override {}

    private:
        /** @brief Take over the number after `--store-volume`, like an options menu would do. */
        Status store_volume() noexcept {
            const Span<const StringView> arguments = m_context->command_line().arguments();
            for (usize i = 1; i + 1 < arguments.size(); ++i) {
                if (arguments[i] != STORE_OPTION) {
                    continue;
                }

                const StringView         text    = arguments[i + 1];
                options::OptionsSettings options = m_context->settings().get<options::OptionsSettings>();
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), options.volume);
                Status status           = StatusCode::InvalidArgument;
                if (error == std::errc{} && end == text.data() + text.size()) {
                    status = m_store->store(options);
                }

                if (!status) {
                    std::printf("%s needs a number from 0 to 100\n", STORE_OPTION.data());
                    return status;
                }

                m_mixer->set_volume(options.volume);
                m_store->save();
                print("Stored");
                break;
            }

            return StatusCode::Ok;
        }

        /** @brief Shipping has no informational log messages, so print directly. */
        void print(const char* action) const noexcept {
            std::printf(
                "%s with volume %u and %u channels\n",
                action,
                m_mixer->get_volume(),
                m_mixer->get_channel_count()
            );
        }

    private:
        app::ApplicationContext* m_context = nullptr;
        config::SettingsStore*   m_store   = nullptr;
        sample_mixer::Mixer*     m_mixer   = nullptr;
    };

} // namespace

/**
 * Starts a project with a plugin and settings. Run it with `--project samples/options --store-volume 30`, then without
 * the second option to find the stored volume. Shipping expects the cooked project from the target wmoge_projects.
 */
int main(int argc, char** argv) {
#if WG_BUILD_SHIPPING
    app::CookedProjectLoader loader(plugin::get_plugin_table());
#else
    project::YamlProjectLoader loader(plugin::get_plugin_table());
#endif
    OptionsSample sample;
    return app::run(sample, {.name = "options", .loader = &loader}, argc, argv);
}
