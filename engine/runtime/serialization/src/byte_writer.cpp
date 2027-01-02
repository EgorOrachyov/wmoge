// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/serialization/byte_writer.hpp>

#include <wmoge/core/assert.hpp>

#include <bit>
#include <cstring>

namespace wmoge::serialization {

    static_assert(std::endian::native == std::endian::little);

    template<typename T>
    void ByteWriter::write(const T& value) noexcept {
        if (reserve(sizeof(T))) {
            std::memcpy(m_bytes.data() + m_position, &value, sizeof(T));
            m_position += sizeof(T);
        }
    }

    void ByteWriter::write_u8(u8 value) noexcept {
        write(value);
    }

    void ByteWriter::write_u16(u16 value) noexcept {
        write(value);
    }

    void ByteWriter::write_u32(u32 value) noexcept {
        write(value);
    }

    void ByteWriter::write_u64(u64 value) noexcept {
        write(value);
    }

    void ByteWriter::write_i8(i8 value) noexcept {
        write(value);
    }

    void ByteWriter::write_i16(i16 value) noexcept {
        write(value);
    }

    void ByteWriter::write_i32(i32 value) noexcept {
        write(value);
    }

    void ByteWriter::write_i64(i64 value) noexcept {
        write(value);
    }

    void ByteWriter::write_f32(f32 value) noexcept {
        write(value);
    }

    void ByteWriter::write_f64(f64 value) noexcept {
        write(value);
    }

    void ByteWriter::write_string_id(StringId value) noexcept {
        write(value);
    }

    void ByteWriter::write_uuid(const Uuid& value) noexcept {
        write(value);
    }

    void ByteWriter::write_bytes(Span<const byte> bytes) noexcept {
        if (reserve(bytes.size()) && !bytes.empty()) {
            std::memcpy(m_bytes.data() + m_position, bytes.data(), bytes.size());
            m_position += bytes.size();
        }
    }

    void ByteWriter::align(usize alignment) noexcept {
        WG_ASSERT(std::has_single_bit(alignment));
        const usize size = (alignment - m_position % alignment) % alignment;
        if (reserve(size) && size) {
            std::memset(m_bytes.data() + m_position, 0, size);
            m_position += size;
        }
    }

    bool ByteWriter::reserve(usize size) noexcept {
        if (m_status && size > m_bytes.size() - m_position) {
            m_status = StatusCode::OutOfCapacity;
        }

        return m_status.is_ok();
    }

} // namespace wmoge::serialization
