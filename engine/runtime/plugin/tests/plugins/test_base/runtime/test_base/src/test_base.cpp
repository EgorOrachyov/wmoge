// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/test_base/test_base.hpp>

#include <wmoge/di/service_registry.hpp>
#include <wmoge/plugin/plugin_context.hpp>
#include <wmoge/plugin/plugin_desc.hpp>

namespace wmoge::test_base {

    u32 Counter::add(u32 value) noexcept {
        return m_sum += value;
    }

    namespace {

        Status register_types(plugin::PluginContext& context) {
            auto* const log = context.find<TypeLog>();
            if (!log) {
                return StatusCode::NotFound;
            }

            ++log->count;
            return StatusCode::Ok;
        }

        Status register_services(plugin::PluginContext& context) {
            context.services().bind<Counter>().to_self();
            context.services().require<Counter>();
            return StatusCode::Ok;
        }

    } // namespace

} // namespace wmoge::test_base

WG_PLUGIN(
    test_base,
    .register_types    = &wmoge::test_base::register_types,
    .register_services = &wmoge::test_base::register_services
);
