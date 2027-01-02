// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::render::detail {

    /** @brief Square part of a texture in texels. */
    struct AtlasTile {
        u32 x    = 0;
        u32 y    = 0;
        u32 size = 0; ///< Zero for none.

        bool operator==(const AtlasTile&) const noexcept = default;
    };

    /** @brief Divides a square texture into tiles whose sizes are powers of two. */
    class TileAllocator {
    public:
        explicit TileAllocator(Allocator& allocator) noexcept
            : m_nodes(allocator) {}

        /** @brief Both sizes are powers of two. */
        Status initialize(u32 size, u32 min_tile) noexcept;

        /** @brief Return a tile of size zero if there is no space. */
        [[nodiscard]] AtlasTile allocate(u32 size) noexcept;
        void free(const AtlasTile& tile) noexcept;

        [[nodiscard]] u32 get_size() const noexcept { return m_size; }

    private:
        enum class Node : u8 {
            Free, ///< As a whole. The nodes below have no meaning.
            Split,
            Used,
        };

        struct Place {
            u32 level = 0; ///< Each level halves the size.
            u32 x     = 0;
            u32 y     = 0;
        };

        [[nodiscard]] Node& get(const Place& place) noexcept;
        [[nodiscard]] static Place get_child(const Place& place, u32 child) noexcept;

        /** @brief Look for the smallest free node that is large enough. */
        void find(const Place& place, u32 level, Place& best, bool& is_found) noexcept;

    private:
        Array<Node> m_nodes; ///< One level after the other.
        u32         m_size        = 0;
        u32         m_level_count = 0;
    };

    /** @brief A visible light that wants a shadow. */
    struct ShadowRequest {
        u32 light      = 0;
        u32 tile_count = 1;    ///< One for a spot light, six for a point light.
        f32 size       = 0.0f; ///< Wanted texels per side.
        f32 importance = 0.0f;
    };

    enum class ShadowWork : u8 {
        Moving,     ///< Copy the static tile and draw the moving objects over it.
        Both,       ///< Draw the static objects first.
        Everything, ///< Draw all objects at once, because the light itself moves.
    };

    struct ShadowUpdate {
        u32        light = 0;
        ShadowWork work  = ShadowWork::Both;
    };

    enum class ShadowState : u8 {
        None,
        Waiting, ///< Gets a tile soon. The light must stay dark.
        Ready,
        NoSpace, ///< The light shines without a shadow.
    };

    /**
     * @brief Decides which lights have a place in the shadow atlas and which tiles are drawn.
     *
     * A tile is kept until something in the range of its light changes. If the wanted tiles do not fit into the atlas,
     * all of them become smaller. Lights lose their shadow only if that is not enough.
     */
    class ShadowCache {
    public:
        static constexpr u32 MIN_TILE  = 128;
        static constexpr u32 MAX_TILE  = 2048;
        static constexpr u32 MAX_SIDES = 6;

        explicit ShadowCache(Allocator& allocator) noexcept;

        Status initialize(u32 atlas_size, u32 max_lights, u32 max_requests) noexcept;

        /** @brief The light itself has changed, so none of its tiles is right. */
        void change_light(u32 light) noexcept { m_entries[light].has_light_changed = true; }

        /** @brief An object in the range of a light has changed. */
        void change_object(u32 light, bool is_static) noexcept;
        void remove_light(u32 light) noexcept;

        /**
         * @brief Assign tiles and choose the work of this frame.
         * @param requests Most important first.
         * @param max_tiles Limit of the updates. The first light may exceed it.
         */
        void update(Span<const ShadowRequest> requests, u32 max_tiles) noexcept;

        /** @brief Work of the last update. */
        [[nodiscard]] Span<const ShadowUpdate> get_updates() const noexcept { return m_updates.as_span(); }

        [[nodiscard]] ShadowState get_state(u32 light) const noexcept;
        [[nodiscard]] Span<const AtlasTile> get_tiles(u32 light) const noexcept {
            return {m_entries[light].tiles, m_entries[light].tile_count};
        }

        /** @brief Lights with tiles, also those outside the view. */
        [[nodiscard]] Span<const u32> get_users() const noexcept { return m_users.as_span(); }

    private:
        struct Entry {
            AtlasTile tiles[MAX_SIDES];
            u32       tile_count         = 0;
            u32       halvings           = 0; ///< Value of m_halvings for which the size was chosen.
            u32       last_update        = 0; ///< Last one in which the light was visible.
            u32       waiting            = 0; ///< Updates since the work was due.
            f32       importance         = 0.0f;
            bool      is_ready           = false;
            bool      has_static_tile    = false; ///< The static tile fits the light.
            bool      has_light_changed  = false;
            bool      has_static_changed = false;
            bool      has_moving_changed = false;
            bool      has_no_space       = false;
            bool      waits_for_space    = false; ///< Until others have smaller tiles.
        };

        struct Work {
            u32  light          = 0;
            u32  order          = 0;
            f32  priority       = 0.0f;
            u32  size           = 0;
            bool has_changes    = false;
            bool has_other_size = false;
        };

        [[nodiscard]] bool allocate(Entry& entry, u32 count, u32 size) noexcept;
        void free_tiles(u32 light) noexcept;

        /** @brief Take the tiles of a light that is less important. Return false if there is none. */
        [[nodiscard]] bool evict(f32 importance) noexcept;
        void assign_space(const ShadowRequest& request, u32 size, bool is_shrinking) noexcept;

        /** @brief Return the wanted texels per side within the limits. */
        [[nodiscard]] f32 get_wanted_size(const ShadowRequest& request, u32 halvings) const noexcept;
        [[nodiscard]] f32 get_wanted_area(Span<const ShadowRequest> requests, u32 halvings) const noexcept;
        void update_halvings(Span<const ShadowRequest> requests) noexcept;

    private:
        TileAllocator       m_tiles;
        Array<Entry>        m_entries; ///< By light.
        Array<u32>          m_users;
        Array<Work>         m_work;
        Array<ShadowUpdate> m_updates;
        u32                 m_update   = 0;
        u32                 m_halvings = 0; ///< How often all wanted sizes are halved to make them fit.
    };

} // namespace wmoge::render::detail
