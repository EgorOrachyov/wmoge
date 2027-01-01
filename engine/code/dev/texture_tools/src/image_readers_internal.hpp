// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/texture_tools/image.hpp>

#include <cstring>

namespace wmoge::texture_tools::detail {

    /** @brief Largest width and height that readers accept, so that damaged files cannot request all memory. */
    inline constexpr u32 MAX_IMAGE_SIZE = 16384;

    /** @brief Reads a file in order. Every step checks the remaining size. */
    class ByteReader {
    public:
        explicit ByteReader(Span<const byte> data)
            : m_data(data) {}

        [[nodiscard]] bool read(usize size, Span<const byte>& out_data) {
            if (size > m_data.size()) {
                return false;
            }

            out_data = m_data.first(size);
            m_data   = m_data.subspan(size);
            return true;
        }

        [[nodiscard]] bool read_u8(u8& out_value) {
            Span<const byte> data;
            if (!read(1, data)) {
                return false;
            }

            out_value = std::to_integer<u8>(data[0]);
            return true;
        }

        [[nodiscard]] Span<const byte> get_rest() const { return m_data; }

    private:
        Span<const byte> m_data;
    };

    [[nodiscard]] inline u8 get_u8(Span<const byte> data, usize offset) {
        return std::to_integer<u8>(data[offset]);
    }

    /** @brief Unpack a zlib stream whose size is known. Return false if it is damaged or has another size. */
    [[nodiscard]] bool inflate_zlib(Span<const byte> data, Span<byte> out_data);

    [[nodiscard]] bool read_png(Span<const byte> file, Image& out_image, std::string& out_error);
    [[nodiscard]] bool read_tga(Span<const byte> file, Image& out_image, std::string& out_error);
    [[nodiscard]] bool read_hdr(Span<const byte> file, Image& out_image, std::string& out_error);

} // namespace wmoge::texture_tools::detail
