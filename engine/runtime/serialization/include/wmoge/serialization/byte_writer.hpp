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
     * @brief Checked little-endian writes to borrowed memory of fixed size.
     * The first error stays. Later writes do nothing, so check `status` once before using the bytes.
     */
    class ByteWriter {
    public:
        explicit ByteWriter(Span<byte> bytes) noexcept
            : m_bytes(bytes) {}

        WG_ENGINE_API void write_u8(u8 value) noexcept;
        WG_ENGINE_API void write_u16(u16 value) noexcept;
        WG_ENGINE_API void write_u32(u32 value) noexcept;
        WG_ENGINE_API void write_u64(u64 value) noexcept;
        WG_ENGINE_API void write_i8(i8 value) noexcept;
        WG_ENGINE_API void write_i16(i16 value) noexcept;
        WG_ENGINE_API void write_i32(i32 value) noexcept;
        WG_ENGINE_API void write_i64(i64 value) noexcept;
        WG_ENGINE_API void write_f32(f32 value) noexcept;
        WG_ENGINE_API void write_f64(f64 value) noexcept;
        WG_ENGINE_API void write_string_id(StringId value) noexcept;
        WG_ENGINE_API void write_uuid(const Uuid& value) noexcept;

        /** @brief Copy all bytes, or none if they do not fit. */
        WG_ENGINE_API void write_bytes(Span<const byte> bytes) noexcept;

        /** @brief Write zeros up to the next multiple of a power of two, counted from the start of the span. */
        WG_ENGINE_API void align(usize alignment) noexcept;

        [[nodiscard]] Status status() const noexcept { return m_status; }
        [[nodiscard]] usize position() const noexcept { return m_position; }

        /** @brief Return the bytes written so far. */
        [[nodiscard]] Span<const byte> written() const noexcept { return m_bytes.first(m_position); }

    private:
        template<typename T>
        void write(const T& value) noexcept;

        [[nodiscard]] bool reserve(usize size) noexcept;

    private:
        Span<byte> m_bytes;
        usize      m_position = 0;
        Status     m_status;
    };

} // namespace wmoge::serialization
