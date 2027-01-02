// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>

namespace wmoge::serialization {

    /**
     * @brief Checked little-endian reads from borrowed memory.
     * The first error stays. Later reads return zero or an empty span, so check `status` once before using the values.
     */
    class ByteReader {
    public:
        explicit ByteReader(Span<const byte> bytes) noexcept
            : m_bytes(bytes) {}

        [[nodiscard]] WG_ENGINE_API u8 read_u8() noexcept;
        [[nodiscard]] WG_ENGINE_API u16 read_u16() noexcept;
        [[nodiscard]] WG_ENGINE_API u32 read_u32() noexcept;
        [[nodiscard]] WG_ENGINE_API u64 read_u64() noexcept;
        [[nodiscard]] WG_ENGINE_API i8 read_i8() noexcept;
        [[nodiscard]] WG_ENGINE_API i16 read_i16() noexcept;
        [[nodiscard]] WG_ENGINE_API i32 read_i32() noexcept;
        [[nodiscard]] WG_ENGINE_API i64 read_i64() noexcept;
        [[nodiscard]] WG_ENGINE_API f32 read_f32() noexcept;
        [[nodiscard]] WG_ENGINE_API f64 read_f64() noexcept;
        [[nodiscard]] WG_ENGINE_API StringId read_string_id() noexcept;
        [[nodiscard]] WG_ENGINE_API Uuid read_uuid() noexcept;

        /** @brief Borrow the next bytes without copying them. */
        [[nodiscard]] WG_ENGINE_API Span<const byte> read_bytes(usize size) noexcept;

        /** @brief Skip to the next multiple of a power of two, counted from the start of the span. */
        WG_ENGINE_API void align(usize alignment) noexcept;

        [[nodiscard]] Status status() const noexcept { return m_status; }
        [[nodiscard]] usize position() const noexcept { return m_position; }
        [[nodiscard]] usize remaining() const noexcept { return m_bytes.size() - m_position; }

    private:
        template<typename T>
        [[nodiscard]] T read() noexcept;

    private:
        Span<const byte> m_bytes;
        usize            m_position = 0;
        Status           m_status;
    };

} // namespace wmoge::serialization
