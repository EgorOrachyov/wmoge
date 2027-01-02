// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/world/world.hpp>

#include "world_loader_internal.hpp"

#include <wmoge/core/memory/memory_utils.hpp>

#include <memory>

namespace wmoge::world {

    World::World(const detail::WorldContext& context, const WorldDesc& desc) noexcept
        : m_entities(desc.definition, {.allocator = context.pages, .max_entities = desc.max_entities}),
          m_allocator(context.allocator),
          m_loader(
              std::construct_at(
                  allocate_storage<detail::WorldLoader>(m_allocator, 1, WG_ALLOC_META("world loader")),
                  context,
                  m_entities,
                  desc.scene
              )
          ) {}

    World::~World() {
        std::destroy_at(m_loader);
        m_allocator.deallocate(m_loader);
    }

    WorldStatus World::get_status() const noexcept {
        return m_loader->get_status();
    }

    Status World::request_region(StringId region, RegionState state, StringId requester) noexcept {
        return m_loader->request({region, requester, state});
    }

    RegionState World::get_region_state(StringId region) const noexcept {
        return m_loader->get_state(region);
    }

    StringView World::format_failure(StringId region, Span<char> buffer) const noexcept {
        return m_loader->format_failure(region, buffer);
    }

} // namespace wmoge::world
