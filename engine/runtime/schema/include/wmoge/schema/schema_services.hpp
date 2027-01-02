// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace schema {
        class TypeRegistry;
    } // namespace schema

    template<>
    struct di::ServiceTraits<schema::TypeRegistry> {
        static constexpr StringView NAME = "schema.type_registry";
    };

} // namespace wmoge
