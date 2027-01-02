// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace input {
        class InputSystem;
        struct InputSystemDesc;
    } // namespace input

    template<>
    struct di::ServiceTraits<input::InputSystem> {
        static constexpr StringView NAME = "input.input_system";
    };

} // namespace wmoge

namespace wmoge::input {

    /**
     * @brief Register the input of the player. Requires the services of `io` and `config`. The program also adds the
     * settings with `schema::register_input`. Further objects, such as one for shortcuts, need no service.
     */
    WG_ENGINE_API void register_services(di::ServiceRegistry& registry, const InputSystemDesc& desc);

} // namespace wmoge::input
