// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <functional>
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

    /** @brief Returns the one-based index of an entity, or zero if it does not exist. */
    using EntityFinder = std::function<u64(const Uuid& id)>;

    /** @brief Like `cook_object`, for objects in large scenes whose entities are found by a function. */
    [[nodiscard]] bool cook_component(
        reflection::ObjectView object,
        const EntityFinder&    find_entity,
        std::vector<byte>&     out_block,
        Diagnostics&           diagnostics
    );

} // namespace wmoge::serialization_tools
