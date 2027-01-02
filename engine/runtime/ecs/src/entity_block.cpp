// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ecs/entity_block.hpp>

#include "log_internal.hpp"
#include "world_state_internal.hpp"

#include <wmoge/core/try.hpp>

#include <cstring>

namespace wmoge::ecs::detail {

    namespace {

        [[nodiscard]] bool is_inside(Span<const u32> offsets, u32 size) noexcept {
            for (const u32 offset : offsets) {
                if (size < sizeof(u64) || offset > size - sizeof(u64)) {
                    return false;
                }
            }

            return true;
        }

        [[nodiscard]] const EntityColumn* find_values(const EntityBlock& block, StringId component) noexcept {
            for (const EntityColumn& column : block.columns) {
                if (column.component == component && !column.values.empty()) {
                    return &column;
                }
            }

            return nullptr;
        }

        /** @brief Replace a one-based index by the 64 bits of a handle. */
        template<typename Function>
        [[nodiscard]] Status
        resolve(byte* values, u32 size, u32 count, Span<const u32> offsets, usize limit, Function&& get) noexcept {
            for (const u32 offset : offsets) {
                for (u32 i = 0; i < count; ++i) {
                    byte* field = values + usize{i} * size + offset;
                    u64   index = 0;
                    std::memcpy(&index, field, sizeof(index));
                    if (index > limit) {
                        return StatusCode::CorruptData;
                    }

                    if (index) {
                        const u64 handle = get(static_cast<usize>(index - 1));
                        std::memcpy(field, &handle, sizeof(handle));
                    }
                }
            }

            return StatusCode::Ok;
        }

    } // namespace

    Status check_blocks(const Registry& registry, Span<const EntityBlock> blocks, u32& out_entity_count) noexcept {
        u64 count = 0;
        for (usize i = 0; i < blocks.size(); ++i) {
            count += blocks[i].entity_count;
            for (const EntityColumn& column : blocks[i].columns) {
                const ComponentId component = registry.find_component(column.component);
                if (component == INVALID_COMPONENT) {
                    WG_LOG_ERROR(LOG_ECS, "Block {} uses the unknown component {}", i, column.component);
                    return StatusCode::InvalidArgument;
                }

                const ComponentInfo& info = registry.get_component_info(component);
                const bool           fits =
                    column.values.empty() || column.values.size() == usize{blocks[i].entity_count} * info.size;
                if (!fits || !is_inside(column.entity_references, info.size)
                    || !is_inside(column.asset_references, info.size)) {
                    WG_LOG_ERROR(LOG_ECS, "Block {} does not match the size of '{}'", i, info.key.name);
                    return StatusCode::InvalidArgument;
                }
            }
        }

        if (count > UINT32_MAX) {
            return StatusCode::OutOfCapacity;
        }

        out_entity_count = static_cast<u32>(count);
        return StatusCode::Ok;
    }

    TypeMask get_mask(const Registry& registry, const EntityBlock& block) noexcept {
        TypeMask mask;
        for (const EntityColumn& column : block.columns) {
            mask.set(registry.find_component(column.component));
        }

        return mask;
    }

    Status copy_block(
        const Registry&    registry,
        const EntityBlock& block,
        u32                first,
        u32                count,
        Chunk&             chunk,
        u32                row,
        Span<const Entity> entities,
        Span<const u64>    asset_handles
    ) noexcept {
        for (u32 i = 0; i < chunk.layout->column_count; ++i) {
            const Column& column = chunk.layout->columns[i];
            if (!column.size) {
                continue;
            }

            const ComponentRecord& component = registry.get_components()[column.component];
            byte*                  values    = chunk.data() + column.offset + usize{row} * column.size;
            const EntityColumn*    source    = find_values(block, component.info.key.id);
            if (!source) {
                component.construct(values, count);
                continue;
            }

            std::memcpy(values, source->values.data() + usize{first} * column.size, usize{count} * column.size);
            WG_TRY(resolve(values, column.size, count, source->entity_references, entities.size(), [&](usize index) {
                return entities[index].hash();
            }));
            WG_TRY(
                resolve(values, column.size, count, source->asset_references, asset_handles.size(), [&](usize index) {
                    return asset_handles[index];
                })
            );
        }

        return StatusCode::Ok;
    }

} // namespace wmoge::ecs::detail
