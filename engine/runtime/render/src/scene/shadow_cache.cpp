// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "shadow_cache_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <bit>

namespace wmoge::render::detail {

    Status TileAllocator::initialize(u32 size, u32 min_tile) noexcept {
        WG_ASSERT(std::has_single_bit(size) && std::has_single_bit(min_tile) && min_tile <= size);
        m_size        = size;
        m_level_count = static_cast<u32>(std::countr_zero(size) - std::countr_zero(min_tile)) + 1;
        u32 count     = 0;
        for (u32 level = 0; level < m_level_count; ++level) {
            count += 1u << (2 * level);
        }

        WG_TRY(m_nodes.try_reserve(count, WG_ALLOC_META("shadow tiles")));
        m_nodes.resize(count);
        return StatusCode::Ok;
    }

    TileAllocator::Node& TileAllocator::get(const Place& place) noexcept {
        const u32 first = ((1u << (2 * place.level)) - 1) / 3;
        return m_nodes[first + (place.y << place.level) + place.x];
    }

    TileAllocator::Place TileAllocator::get_child(const Place& place, u32 child) noexcept {
        return {.level = place.level + 1, .x = place.x * 2 + child % 2, .y = place.y * 2 + child / 2};
    }

    void TileAllocator::find(const Place& place, u32 level, Place& best, bool& is_found) noexcept {
        const Node node = get(place);
        if (node == Node::Free && (!is_found || place.level > best.level)) {
            best     = place;
            is_found = true;
        }

        for (u32 i = 0; i < 4 && node == Node::Split && place.level < level; ++i) {
            find(get_child(place, i), level, best, is_found);
            if (is_found && best.level == level) {
                return;
            }
        }
    }

    AtlasTile TileAllocator::allocate(u32 size) noexcept {
        WG_ASSERT(std::has_single_bit(size) && size <= m_size);
        const auto level = static_cast<u32>(std::countr_zero(m_size) - std::countr_zero(size));
        WG_ASSERT(level < m_level_count, "The tile is too small");

        Place place;
        bool  is_found = false;
        find({}, level, place, is_found);
        if (!is_found) {
            return {};
        }

        while (place.level < level) {
            get(place) = Node::Split;
            for (u32 i = 0; i < 4; ++i) {
                get(get_child(place, i)) = Node::Free;
            }

            place = get_child(place, 0);
        }

        get(place) = Node::Used;
        return {.x = place.x * size, .y = place.y * size, .size = size};
    }

    void TileAllocator::free(const AtlasTile& tile) noexcept {
        Place place{
            .level = static_cast<u32>(std::countr_zero(m_size) - std::countr_zero(tile.size)),
            .x     = tile.x / tile.size,
            .y     = tile.y / tile.size,
        };
        WG_ASSERT(get(place) == Node::Used, "The tile was already freed");
        get(place) = Node::Free;

        // Join four free neighbors.
        while (place.level > 0) {
            place = {.level = place.level - 1, .x = place.x / 2, .y = place.y / 2};
            for (u32 i = 0; i < 4; ++i) {
                if (get(get_child(place, i)) != Node::Free) {
                    return;
                }
            }

            get(place) = Node::Free;
        }
    }

    namespace {

        // Small changes of the size on screen must not draw a tile again.
        constexpr f32 GROW_LIMIT   = 1.25f;
        constexpr f32 SHRINK_LIMIT = 0.4f;

        // Lights of similar importance must not take the space from each other in turn.
        constexpr f32 EVICT_LIMIT = 1.25f;

        // The sizes grow again when they would fill less than this part of the atlas, so they do not change all the time.
        constexpr f32 GROW_AGAIN_LIMIT = 0.75f;
        constexpr u32 MAX_HALVINGS     = std::countr_zero(ShadowCache::MAX_TILE / ShadowCache::MIN_TILE);

        [[nodiscard]] u32 to_tile_size(f32 wanted) noexcept {
            return std::bit_ceil(static_cast<u32>(wanted));
        }

        [[nodiscard]] bool is_other_size(u32 current, u32 size, f32 wanted) noexcept {
            const auto old = static_cast<f32>(current);
            return size > current ? wanted > old * GROW_LIMIT : size < current && wanted < old * SHRINK_LIMIT;
        }

    } // namespace

    ShadowCache::ShadowCache(Allocator& allocator) noexcept
        : m_tiles(allocator),
          m_entries(allocator),
          m_users(allocator),
          m_work(allocator),
          m_updates(allocator) {}

    Status ShadowCache::initialize(u32 atlas_size, u32 max_lights, u32 max_requests) noexcept {
        WG_TRY(m_tiles.initialize(atlas_size, MIN_TILE));
        WG_TRY(m_entries.try_reserve(max_lights, WG_ALLOC_META("shadow tiles")));
        WG_TRY(m_users.try_reserve(max_lights, WG_ALLOC_META("shadow tiles")));
        WG_TRY(m_work.try_reserve(max_requests, WG_ALLOC_META("shadow tiles")));
        WG_TRY(m_updates.try_reserve(max_requests, WG_ALLOC_META("shadow tiles")));
        m_entries.resize(max_lights);
        return StatusCode::Ok;
    }

    void ShadowCache::change_object(u32 light, bool is_static) noexcept {
        Entry& entry                                                      = m_entries[light];
        (is_static ? entry.has_static_changed : entry.has_moving_changed) = true;
    }

    void ShadowCache::remove_light(u32 light) noexcept {
        free_tiles(light);
        m_entries[light] = {};
    }

    ShadowState ShadowCache::get_state(u32 light) const noexcept {
        const Entry& entry = m_entries[light];
        if (entry.tile_count > 0) {
            return entry.is_ready ? ShadowState::Ready : ShadowState::Waiting;
        }

        if (entry.waits_for_space) {
            return ShadowState::Waiting;
        }

        return entry.has_no_space ? ShadowState::NoSpace : ShadowState::None;
    }

    bool ShadowCache::allocate(Entry& entry, u32 count, u32 size) noexcept {
        // Smaller tiles always fit into the old ones.
        const bool is_smaller = entry.tile_count == count && size < entry.tiles[0].size;
        const auto free_old   = [&] {
            for (u32 i = 0; i < entry.tile_count; ++i) {
                m_tiles.free(entry.tiles[i]);
            }
        };
        if (is_smaller) {
            free_old();
        }

        AtlasTile tiles[MAX_SIDES];
        for (u32 i = 0; i < count; ++i) {
            tiles[i] = m_tiles.allocate(size);
            if (tiles[i].size == 0) {
                for (u32 k = 0; k < i; ++k) {
                    m_tiles.free(tiles[k]);
                }

                return false;
            }
        }

        // A light that changes its size still has its old tiles.
        if (!is_smaller) {
            free_old();
        }

        std::copy_n(tiles, count, entry.tiles);
        entry.tile_count      = count;
        entry.halvings        = m_halvings;
        entry.has_static_tile = false;
        return true;
    }

    void ShadowCache::free_tiles(u32 light) noexcept {
        Entry& entry = m_entries[light];
        if (entry.tile_count == 0) {
            return;
        }

        for (u32 i = 0; i < entry.tile_count; ++i) {
            m_tiles.free(entry.tiles[i]);
        }

        entry.tile_count                   = 0;
        entry.is_ready                     = false;
        entry.has_static_tile              = false;
        *std::ranges::find(m_users, light) = m_users.back();
        m_users.pop_back();
    }

    bool ShadowCache::evict(f32 importance) noexcept {
        // Lights outside the view come first, beginning with the one that was visible the longest time ago.
        const u32* victim = nullptr;
        for (const u32& user : m_users) {
            const Entry& entry      = m_entries[user];
            const bool   is_visible = entry.last_update == m_update;
            if (is_visible && entry.importance * EVICT_LIMIT >= importance) {
                continue;
            }

            if (victim == nullptr) {
                victim = &user;
                continue;
            }

            const Entry& best = m_entries[*victim];
            if (entry.last_update < best.last_update
                || (entry.last_update == best.last_update && entry.importance < best.importance)) {
                victim = &user;
            }
        }

        if (victim == nullptr) {
            return false;
        }

        free_tiles(*victim);
        return true;
    }

    f32 ShadowCache::get_wanted_size(const ShadowRequest& request, u32 halvings) const noexcept {
        // No light takes more than a quarter of the atlas.
        const u32      half     = m_tiles.get_size() / 2;
        const u32      largest  = std::max(std::min(request.tile_count > 1 ? half / 4 : half, MAX_TILE), MIN_TILE);
        constexpr auto SMALLEST = static_cast<f32>(MIN_TILE);
        const f32      size     = std::clamp(request.size, SMALLEST, static_cast<f32>(largest));
        return std::max(size / static_cast<f32>(1u << halvings), SMALLEST);
    }

    f32 ShadowCache::get_wanted_area(Span<const ShadowRequest> requests, u32 halvings) const noexcept {
        f32 area = 0.0f;
        for (const ShadowRequest& request : requests) {
            const auto size = static_cast<f32>(to_tile_size(get_wanted_size(request, halvings)));
            area += size * size * static_cast<f32>(request.tile_count);
        }

        return area;
    }

    void ShadowCache::update_halvings(Span<const ShadowRequest> requests) noexcept {
        const auto size = static_cast<f32>(m_tiles.get_size());
        const f32  area = size * size;
        while (m_halvings < MAX_HALVINGS && get_wanted_area(requests, m_halvings) > area) {
            ++m_halvings;
        }

        while (m_halvings > 0 && get_wanted_area(requests, m_halvings - 1) < area * GROW_AGAIN_LIMIT) {
            --m_halvings;
        }
    }

    void ShadowCache::assign_space(const ShadowRequest& request, u32 size, bool is_shrinking) noexcept {
        Entry& entry = m_entries[request.light];
        if (entry.tile_count != 0 && entry.tile_count != request.tile_count) {
            free_tiles(request.light); // The type of the light has changed.
        }

        if (entry.tile_count != 0) {
            return;
        }

        // First take the space of lights outside the view, then a smaller tile, then the space of smaller lights.
        bool is_done = allocate(entry, request.tile_count, size);
        while (!is_done && evict(0.0f)) {
            is_done = allocate(entry, request.tile_count, size);
        }

        for (u32 smaller = size / 2; !is_done && smaller >= MIN_TILE; smaller /= 2) {
            is_done = allocate(entry, request.tile_count, smaller);
        }

        while (!is_done && !is_shrinking && evict(request.importance)) {
            is_done = allocate(entry, request.tile_count, size);
        }

        entry.waits_for_space = !is_done && is_shrinking;
        entry.has_no_space    = !is_done && !is_shrinking;
        if (is_done) {
            m_users.push_back(request.light);
        }
    }

    void ShadowCache::update(Span<const ShadowRequest> requests, u32 max_tiles) noexcept {
        ++m_update;
        m_updates.clear();
        m_work.clear();
        update_halvings(requests);
        bool is_shrinking = false;
        for (const ShadowRequest& request : requests) {
            Entry& entry      = m_entries[request.light];
            entry.importance  = request.importance;
            entry.last_update = m_update;
            is_shrinking      = is_shrinking || (entry.tile_count > 0 && entry.halvings < m_halvings);
        }

        for (const ShadowRequest& request : requests) {
            const f32 wanted = get_wanted_size(request, m_halvings);
            const u32 size   = to_tile_size(wanted);
            assign_space(request, size, is_shrinking);
            Entry& entry = m_entries[request.light];
            if (entry.tile_count == 0) {
                continue;
            }

            const u32 current = entry.tiles[0].size;
            if (size == current) {
                entry.halvings = m_halvings;
            }

            const bool has_changes =
                !entry.is_ready || entry.has_light_changed || entry.has_static_changed || entry.has_moving_changed;
            const bool has_other_size = entry.halvings != m_halvings || is_other_size(current, size, wanted);
            if (has_changes || has_other_size) {
                m_work.push_back({
                    .light          = request.light,
                    .order          = !entry.is_ready ? 1u : (entry.has_light_changed ? 0u : 2u),
                    .priority       = request.importance * static_cast<f32>(1 + entry.waiting),
                    .size           = size,
                    .has_changes    = has_changes,
                    .has_other_size = has_other_size,
                });
            }
        }

        std::ranges::sort(m_work, [](const Work& a, const Work& b) {
            if (a.order != b.order) {
                return a.order < b.order;
            }

            return a.priority != b.priority ? a.priority > b.priority : a.light < b.light;
        });

        u32 left = max_tiles;
        for (const Work& work : m_work) {
            Entry& entry = m_entries[work.light];
            if (entry.tile_count > left && !m_updates.empty()) {
                ++entry.waiting; // A smaller light may still fit.
                continue;
            }

            // Without space, the old size stays.
            if (work.has_other_size && !allocate(entry, entry.tile_count, work.size) && !work.has_changes) {
                continue;
            }

            left -= std::min(entry.tile_count, left);
            ShadowWork kind = ShadowWork::Moving;
            if (entry.is_ready && entry.has_light_changed) {
                kind                  = ShadowWork::Everything;
                entry.has_static_tile = false;
            } else if (!entry.has_static_tile || entry.has_static_changed) {
                kind                  = ShadowWork::Both;
                entry.has_static_tile = true;
            }

            entry.is_ready           = true;
            entry.waiting            = 0;
            entry.has_light_changed  = false;
            entry.has_static_changed = false;
            entry.has_moving_changed = false;
            m_updates.push_back({.light = work.light, .work = kind});
        }
    }

} // namespace wmoge::render::detail
