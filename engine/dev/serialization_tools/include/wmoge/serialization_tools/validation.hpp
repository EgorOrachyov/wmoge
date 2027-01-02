// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

namespace wmoge::serialization_tools {

    /**
     * @brief Check all fields against their type and schema attributes.
     * Reading and cooking call this function. Editors call it after changes.
     */
    bool validate(reflection::ObjectView object, Diagnostics& diagnostics);

} // namespace wmoge::serialization_tools
