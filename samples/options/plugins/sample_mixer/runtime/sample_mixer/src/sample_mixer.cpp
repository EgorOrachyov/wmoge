// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_desc.hpp>
#include <wmoge/sample_mixer/mixer.hpp>
#include <wmoge/sample_mixer/sample_mixer_settings.generated.hpp>
#include <wmoge/schema/schema_services.hpp>

namespace wmoge::sample_mixer {

    namespace {

        class SampleMixer final : public Mixer {
        public:
            Status initialize(const SampleMixerSettings& settings) noexcept {
                m_channel_count = settings.channels;
                return StatusCode::Ok;
            }

            void shutdown() noexcept {}

            void set_volume(u32 percent) noexcept override { m_volume = percent; }
            [[nodiscard]] u32 get_volume() const noexcept override { return m_volume; }
            [[nodiscard]] u32 get_channel_count() const noexcept override { return m_channel_count; }

        private:
            u32 m_channel_count = 0;
            u32 m_volume        = 0;
        };

        Status register_types(plugin::PluginContext& context) {
            auto* const types = context.find<schema::TypeRegistry>();
            return types ? schema::register_sample_mixer(*types) : Status(StatusCode::NotFound);
        }

        Status register_services(plugin::PluginContext& context) {
            const auto* const settings = context.find<config::Settings>();
            if (!settings) {
                return StatusCode::NotFound;
            }

            context.services().bind<Mixer>().to<SampleMixer>().lifecycle(settings->get<SampleMixerSettings>());
            return StatusCode::Ok;
        }

    } // namespace

} // namespace wmoge::sample_mixer

WG_PLUGIN(
    sample_mixer,
    .register_types    = &wmoge::sample_mixer::register_types,
    .register_services = &wmoge::sample_mixer::register_services
);
