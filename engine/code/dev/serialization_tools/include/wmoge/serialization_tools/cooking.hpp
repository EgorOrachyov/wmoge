// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <vector>

namespace wmoge::serialization_tools {

    /**
     * @brief Validate an object and convert it to a cooked block without its `editor_only` fields.
     * Equal objects give identical bytes. Entity references become indices into the entities of the scene.
     * Fails if the diagnostics already contain problems, such as unknown fields of the file.
     */
    [[nodiscard]] bool cook_object(
        reflection::ObjectView object,
        Span<const Uuid>       entities,
        std::vector<byte>&     out_block,
        Diagnostics&           diagnostics
    );

} // namespace wmoge::serialization_tools
