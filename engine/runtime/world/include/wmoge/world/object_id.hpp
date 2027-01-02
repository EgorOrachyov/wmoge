// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>
#include <wmoge/schema/schema.hpp>

namespace wmoge::world {

    using schema::ObjectId;

    /**
     * @brief Return the identity of a node below another object or in a file.
     * @param parent ID of the file, or of the object that contains the node.
     * @param path Node IDs from the outside to the inside. Several calls with parts of a path give the same result.
     */
    [[nodiscard]] WG_ENGINE_API ObjectId make_object_id(const Uuid& parent, Span<const u64> path) noexcept;

} // namespace wmoge::world
