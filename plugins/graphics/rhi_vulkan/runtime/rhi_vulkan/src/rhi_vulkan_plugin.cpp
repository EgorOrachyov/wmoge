// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/config_services.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_desc.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_settings.generated.hpp>
#include <wmoge/schema/schema_services.hpp>

namespace wmoge::rhi_vulkan {

    namespace {

        Status register_plugin_types(plugin::PluginContext& context) {
            auto* const types = context.find<schema::TypeRegistry>();
            return types ? schema::register_rhi_vulkan(*types) : Status{};
        }

        Status register_plugin_services(plugin::PluginContext& context) {
            const auto domain = memory::register_domain({.name = "rhi_vulkan"});
            WG_TRY(domain.status());
            rhi::DeviceDesc desc{.memory_domain = domain.value()};
            if (const auto* const settings = context.find<config::Settings>()) {
                // The settings outlive all services, so the device may borrow the name.
                const auto& values      = settings->get<RhiVulkanSettings>();
                desc.adapter_name       = values.adapter;
                desc.needs_presentation = values.presentation;
                desc.enables_validation = desc.enables_validation || values.validation;
                desc.frames_in_flight   = values.frames_in_flight;
                desc.memory_budget      = values.memory_budget;
            }

            register_services(context.services(), desc);
            return StatusCode::Ok;
        }

    } // namespace

} // namespace wmoge::rhi_vulkan

WG_PLUGIN(
    rhi_vulkan,
    .register_types    = &wmoge::rhi_vulkan::register_plugin_types,
    .register_services = &wmoge::rhi_vulkan::register_plugin_services
);
