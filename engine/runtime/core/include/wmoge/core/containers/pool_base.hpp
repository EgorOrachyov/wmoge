// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/handle.hpp>

#include <limits>
#include <memory>
#include <utility>

namespace wmoge::detail {

    inline constexpr u32 NO_SLOT = (std::numeric_limits<u32>::max)();

    /** @brief Stores lifetime and FIFO reuse metadata separately from the object. */
    struct SlotInfo {
        u32  generation = 1;
        u32  next       = NO_SLOT;
        bool live       = false;
    };

    /** @brief FIFO slot management shared by inline and paged storage. */
    template<typename T, typename Tag, typename Storage>
    class PoolBase {
    public:
        PoolBase(const PoolBase&)            = delete;
        PoolBase& operator=(const PoolBase&) = delete;

        [[nodiscard]] usize size() const noexcept { return m_size; }
        [[nodiscard]] usize capacity() const noexcept { return m_capacity; }
        [[nodiscard]] usize available() const noexcept { return m_free; }
        [[nodiscard]] bool empty() const noexcept { return !m_size; }
        [[nodiscard]] bool full() const noexcept { return !m_free; }

        template<typename... Args>
        [[nodiscard]] Handle<Tag> try_emplace(Args&&... args) {
            if (full()) {
                return {};
            }

            const auto index = m_first;
            auto&      info  = storage().info(index);
            m_first          = info.next;
            if (m_first == NO_SLOT) {
                m_last = NO_SLOT;
            }
            --m_free;
            std::construct_at(storage().slot(index), std::forward<Args>(args)...);
            info.live = true;
            ++m_size;
            return Handle<Tag>(index, info.generation);
        }

        template<typename... Args>
        [[nodiscard]] Handle<Tag> emplace(Args&&... args) {
            auto h = try_emplace(std::forward<Args>(args)...);
            WG_VERIFY(h);
            return h;
        }

        [[nodiscard]] bool is_valid(Handle<Tag> h) const noexcept {
            if (!h || h.m_index >= m_capacity) {
                return false;
            }

            const auto& info = storage().info(h.m_index);
            return info.live && info.generation == h.m_generation;
        }

        T* find(Handle<Tag> h) noexcept { return is_valid(h) ? storage().slot(h.m_index) : nullptr; }
        const T* find(Handle<Tag> h) const noexcept { return is_valid(h) ? storage().slot(h.m_index) : nullptr; }

        T& get(Handle<Tag> h) noexcept {
            WG_VERIFY(is_valid(h));
            return *storage().slot(h.m_index);
        }

        const T& get(Handle<Tag> h) const noexcept {
            WG_VERIFY(is_valid(h));
            return *storage().slot(h.m_index);
        }

        void destroy(Handle<Tag> h) noexcept {
            WG_VERIFY(is_valid(h));
            auto& info = storage().info(h.m_index);
            info.live  = false;
            --m_size;
            std::destroy_at(storage().slot(h.m_index));
            if (++info.generation != 0) {
                enqueue(h.m_index);
            }
        }

        void clear() noexcept {
            for (u32 i = 0; i < m_capacity; ++i) {
                auto& info = storage().info(i);
                if (info.live) {
                    destroy(Handle<Tag>(i, info.generation));
                }
            }
        }

        template<typename F>
        void for_each(F&& visit) {
            visit_live(*this, visit);
        }

        template<typename F>
        void for_each(F&& visit) const {
            visit_live(*this, visit);
        }

    protected:
        PoolBase()  = default;
        ~PoolBase() = default;

        void add_slots(usize count) noexcept {
            WG_VERIFY(count <= NO_SLOT - m_capacity);
            for (usize i = 0; i < count; ++i) {
                enqueue(m_capacity++);
            }
        }

        /** @brief Forget all slots before their storage is freed. Requires an empty pool. */
        void remove_slots() noexcept {
            WG_VERIFY(empty());
            m_first    = NO_SLOT;
            m_last     = NO_SLOT;
            m_capacity = 0;
            m_free     = 0;
        }

    private:
        template<typename Self, typename F>
        static void visit_live(Self& self, F& visit) {
            for (u32 i = 0; i < self.m_capacity; ++i) {
                auto& info = self.storage().info(i);
                if (info.live) {
                    visit(Handle<Tag>(i, info.generation), *self.storage().slot(i));
                }
            }
        }

        Storage& storage() noexcept { return static_cast<Storage&>(*this); }
        const Storage& storage() const noexcept { return static_cast<const Storage&>(*this); }

        void enqueue(u32 index) noexcept {
            storage().info(index).next = NO_SLOT;
            if (m_last == NO_SLOT) {
                m_first = index;
            } else {
                storage().info(m_last).next = index;
            }

            m_last = index;
            ++m_free;
        }

    private:
        u32 m_first    = NO_SLOT;
        u32 m_last     = NO_SLOT;
        u32 m_capacity = 0;
        u32 m_free     = 0;
        u32 m_size     = 0;
    };

} // namespace wmoge::detail
