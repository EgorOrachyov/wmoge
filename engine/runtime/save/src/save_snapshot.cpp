// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/save/save_snapshot.hpp>

#include <wmoge/core/assert.hpp>
#include <wmoge/core/memory/memory_utils.hpp>

#include "save_values_internal.hpp"

namespace wmoge::save {

    namespace {

        /** @brief Copies what a struct refers to and lets the copy refer to it. */
        class Copier {
        public:
            Copier(SaveSnapshot& snapshot, const SaveAssets* assets) noexcept
                : m_snapshot(snapshot),
                  m_assets(assets) {}

            void copy_fields(const schema::SaveTable& table, const byte* source, byte* target) noexcept {
                if (!table.has_arrays && !table.has_assets) {
                    return;
                }

                for (const schema::SaveField& field : table.fields) {
                    copy_value(*field.value, source + field.offset, target + field.offset);
                }
            }

        private:
            void copy_value(const schema::SaveValue& value, const byte* source, byte* target) noexcept {
                switch (value.kind) {
                    case schema::SaveKind::Asset:
                        copy_asset(value, source, target);
                        break;
                    case schema::SaveKind::String:
                    case schema::SaveKind::Array:
                        copy_array(value, source, target);
                        break;
                    case schema::SaveKind::Struct:
                        copy_fields(*value.table, source, target);
                        break;
                    case schema::SaveKind::FixedArray:
                        copy_elements(*value.element, source, target, value.count);
                        break;
                    case schema::SaveKind::Optional:
                        if (detail::load<u8>(source + value.element->size)) {
                            copy_value(*value.element, source, target);
                        }

                        break;
                    default:
                        break; // Plain values were copied together with their struct.
                }
            }

            void copy_elements(const schema::SaveValue& element, const byte* source, byte* target, u32 count) noexcept {
                if (detail::is_plain(element)) {
                    return;
                }

                for (u32 i = 0; i < count; ++i) {
                    copy_value(element, source + usize{i} * element.size, target + usize{i} * element.size);
                }
            }

            void copy_array(const schema::SaveValue& value, const byte* source, byte* target) noexcept {
                auto       array     = detail::load<schema::CookedString>(source);
                const bool is_text   = value.kind == schema::SaveKind::String;
                const u32  size      = is_text ? 1 : value.element->size;
                const u32  alignment = is_text ? 1 : value.element->alignment;
                const auto elements  = source + array.offset;
                void*      copy      = nullptr;
                if (array.count) {
                    copy = m_snapshot.allocate(usize{array.count} * size, alignment);
                }

                if (!copy) {
                    detail::store(target, schema::CookedString{});
                    return;
                }

                std::memcpy(copy, elements, usize{array.count} * size);
                array.offset = detail::get_offset(target, copy);
                detail::store(target, array);
                if (!is_text) {
                    copy_elements(*value.element, elements, static_cast<byte*>(copy), array.count);
                }
            }

            /** @brief The copy refers to the ID instead of the asset, which can be unloaded before the encoding. */
            void copy_asset(const schema::SaveValue& value, const byte* source, byte* target) noexcept {
                const u64         handle = detail::load<u64>(source);
                const Uuid        id     = handle && m_assets ? m_assets->get_id(value.target, handle) : Uuid{};
                const Uuid* const copy   = id ? m_snapshot.copy(id) : nullptr;
                detail::store(target, reinterpret_cast<u64>(copy));
            }

        private:
            SaveSnapshot&     m_snapshot;
            const SaveAssets* m_assets;
        };

    } // namespace

    void* SaveMemory::allocate(usize size, usize alignment) noexcept {
        WG_VERIFY(size && is_valid_alignment(alignment) && alignment <= Allocator::DEFAULT_ALIGNMENT);
        usize used = m_used.load(std::memory_order_relaxed);
        for (;;) {
            const usize start = (used + alignment - 1) & ~(alignment - 1);
            if (start > m_block.size() || size > m_block.size() - start) {
                m_is_exhausted.store(true, std::memory_order_relaxed);
                return nullptr;
            }

            if (m_used.compare_exchange_weak(used, start + size, std::memory_order_relaxed)) {
                return m_block.data() + start;
            }
        }
    }

    void* SaveSnapshot::allocate(usize size, usize alignment) noexcept {
        return m_memory->allocate(size, alignment);
    }

    const void* SaveSnapshot::copy_structs(const schema::SaveTable* table, const void* values, usize count) noexcept {
        WG_VERIFY(table, "The type has no fields with the attribute `save`");
        if (!count) {
            return nullptr;
        }

        const usize size   = count * table->size;
        auto* const target = static_cast<byte*>(allocate(size, table->alignment));
        if (!target) {
            return nullptr;
        }

        const auto* const source = static_cast<const byte*>(values);
        std::memcpy(target, source, size);
        Copier copier(*this, m_assets);
        for (usize i = 0; i < count; ++i) {
            copier.copy_fields(*table, source + i * table->size, target + i * table->size);
        }

        return target;
    }

} // namespace wmoge::save
