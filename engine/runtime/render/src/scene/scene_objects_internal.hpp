// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>

#include <algorithm>

namespace wmoge::render::detail {

    /** @brief Objects of one kind in a scene, selected by the index of their handle. */
    template<typename Desc>
    class SceneObjects {
    public:
        struct Record {
            Desc desc;
            bool is_alive = false; ///< Applied and not removed.
        };

        explicit SceneObjects(Allocator& allocator) noexcept
            : m_records(allocator) {}

        Status initialize(u32 capacity) noexcept {
            const Status status = m_records.try_reserve(capacity, WG_ALLOC_META("scene objects"));
            if (status) {
                m_records.resize(capacity);
            }

            return status;
        }

        void set(u32 index, const Desc& desc) noexcept {
            Record& record = m_records[index];
            m_count += record.is_alive ? 0 : 1;
            m_index_count = std::max(m_index_count, index + 1);
            record        = {.desc = desc, .is_alive = true};
        }

        void remove(u32 index) noexcept {
            m_records[index] = {};
            --m_count;
        }

        [[nodiscard]] bool is_alive(u32 index) const noexcept { return m_records[index].is_alive; }
        [[nodiscard]] const Desc& get(u32 index) const noexcept { return m_records[index].desc; }
        [[nodiscard]] u32 get_count() const noexcept { return m_count; }

        /** @brief Call a function with the index and the values of each object. */
        template<typename F>
        void for_each(F&& visit) const {
            for (u32 i = 0; i < m_index_count; ++i) {
                if (m_records[i].is_alive) {
                    visit(i, m_records[i].desc);
                }
            }
        }

    private:
        Array<Record> m_records;
        u32           m_index_count = 0; ///< One more than the highest index used so far.
        u32           m_count       = 0;
    };

} // namespace wmoge::render::detail
