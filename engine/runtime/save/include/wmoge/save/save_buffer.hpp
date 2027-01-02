// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::save {

    /** @brief Growing bytes. Keeps its memory when cleared, so later saves of the same size allocate nothing. */
    class SaveBuffer {
    public:
        explicit SaveBuffer(Allocator& allocator) noexcept
            : m_allocator(allocator) {}
        ~SaveBuffer() { release(); }

        SaveBuffer(const SaveBuffer&)            = delete;
        SaveBuffer& operator=(const SaveBuffer&) = delete;

        /** @brief Ensure capacity for this total size. */
        WG_ENGINE_API Status reserve(usize capacity) noexcept;

        /** @brief Append uninitialized bytes and return them, or null without memory. */
        [[nodiscard]] WG_ENGINE_API byte* grow(usize size) noexcept;

        /** @brief Drop all bytes behind this size. */
        WG_ENGINE_API void truncate(usize size) noexcept;

        void clear() noexcept { m_size = 0; }
        WG_ENGINE_API void release() noexcept;

        [[nodiscard]] usize size() const noexcept { return m_size; }
        [[nodiscard]] Span<byte> bytes() noexcept { return {m_data, m_size}; }
        [[nodiscard]] Span<const byte> bytes() const noexcept { return {m_data, m_size}; }

    private:
        Allocator& m_allocator;
        byte*      m_data     = nullptr;
        usize      m_size     = 0;
        usize      m_capacity = 0;
    };

} // namespace wmoge::save
