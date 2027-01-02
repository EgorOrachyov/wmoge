// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/math/affine.hpp>
#include <wmoge/math/vec.hpp>

namespace wmoge::render::detail {

    /** @brief Place of a grid of probes in the atlas. */
    struct ProbePlacement {
        Vec3u offset;
        Vec3u size;
        u32   axes[3] = {0, 1, 2}; ///< Axis of the atlas for each axis of the grid.
    };

    /** @brief Divides a 3D texture among the grids of all volumes. They can be turned to fit. */
    class ProbeAtlas {
    public:
        explicit ProbeAtlas(Allocator& allocator) noexcept
            : m_boxes(allocator) {}

        /** @brief Choose a size with room for at least this number of probes. */
        Status initialize(u32 max_probes, u32 max_volumes) noexcept;

        /** @brief Return nothing if no free box is large enough. */
        [[nodiscard]] Optional<ProbePlacement> allocate(const Vec3u& counts) noexcept;
        void free(const ProbePlacement& placement) noexcept;

        /** @brief Map a box of size 1 around the origin to texture coordinates. Its outer probes lie on its surface. */
        [[nodiscard]] Affine3 get_atlas_from_unit(const ProbePlacement& placement, const Vec3u& counts) const noexcept;

        [[nodiscard]] const Vec3u& get_size() const noexcept { return m_size; }
        [[nodiscard]] u32 get_probe_count() const noexcept { return m_probe_count; }

    private:
        struct Box {
            Vec3u begin;
            Vec3u end;
        };

        [[nodiscard]] bool is_free(const Box& box) const noexcept;

    private:
        Array<Box> m_boxes;
        Vec3u      m_size;
        u32        m_probe_count = 0; ///< In use.
    };

} // namespace wmoge::render::detail
