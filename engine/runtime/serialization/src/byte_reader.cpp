// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/serialization/byte_reader.hpp>

#include <wmoge/core/assert.hpp>

#include <bit>
#include <cstring>

namespace wmoge::serialization {

    static_assert(std::endian::native == std::endian::little);

    template<typename T>
    T ByteReader::read() noexcept {
        T          value{};
        const auto bytes = read_bytes(sizeof(T));
        if (!bytes.empty()) {
            std::memcpy(&value, bytes.data(), sizeof(T));
        }

        return value;
    }

    u8 ByteReader::read_u8() noexcept {
        return read<u8>();
    }

    u16 ByteReader::read_u16() noexcept {
        return read<u16>();
    }

    u32 ByteReader::read_u32() noexcept {
        return read<u32>();
    }

    u64 ByteReader::read_u64() noexcept {
        return read<u64>();
    }

    i8 ByteReader::read_i8() noexcept {
        return read<i8>();
    }

    i16 ByteReader::read_i16() noexcept {
        return read<i16>();
    }

    i32 ByteReader::read_i32() noexcept {
        return read<i32>();
    }

    i64 ByteReader::read_i64() noexcept {
        return read<i64>();
    }

    f32 ByteReader::read_f32() noexcept {
        return read<f32>();
    }

    f64 ByteReader::read_f64() noexcept {
        return read<f64>();
    }

    StringId ByteReader::read_string_id() noexcept {
        return read<StringId>();
    }

    Uuid ByteReader::read_uuid() noexcept {
        return read<Uuid>();
    }

    Span<const byte> ByteReader::read_bytes(usize size) noexcept {
        if (!m_status) {
            return {};
        }

        if (size > remaining()) {
            m_status = StatusCode::EndOfData;
            return {};
        }

        const auto bytes = m_bytes.subspan(m_position, size);
        m_position += size;
        return bytes;
    }

    void ByteReader::align(usize alignment) noexcept {
        WG_ASSERT(std::has_single_bit(alignment));
        static_cast<void>(read_bytes((alignment - m_position % alignment) % alignment));
    }

} // namespace wmoge::serialization
