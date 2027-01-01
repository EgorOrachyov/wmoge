// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "image_readers_internal.hpp"

#include <algorithm>

namespace wmoge::texture_tools::detail {

    namespace {

        constexpr u32 MAX_CODE_LENGTH = 15;

        /** @brief Canonical Huffman code. */
        struct Code {
            u16 counts[MAX_CODE_LENGTH + 1]{}; ///< Symbols of each length.
            u16 symbols[288]{};                ///< In the order of their codes.

            /** @brief Return false if the lengths describe more codes than exist. */
            [[nodiscard]] bool build(Span<const u8> lengths) {
                std::ranges::fill(counts, u16{0});
                for (const u8 length : lengths) {
                    ++counts[length];
                }

                counts[0] = 0;
                u16 offsets[MAX_CODE_LENGTH + 2]{};
                i32 left = 1;
                for (u32 i = 1; i <= MAX_CODE_LENGTH; ++i) {
                    left = left * 2 - counts[i];
                    if (left < 0) {
                        return false;
                    }

                    offsets[i + 1] = static_cast<u16>(offsets[i] + counts[i]);
                }

                for (usize i = 0; i < lengths.size(); ++i) {
                    if (lengths[i] != 0) {
                        symbols[offsets[lengths[i]]++] = static_cast<u16>(i);
                    }
                }

                return true;
            }
        };

        class Inflater {
        public:
            Inflater(Span<const byte> data, Span<byte> out_data)
                : m_data(data),
                  m_output(out_data) {}

            [[nodiscard]] bool run() {
                bool is_last = false;
                while (!is_last && !m_has_failed) {
                    is_last          = read_bits(1) != 0;
                    const u32  type  = read_bits(2);
                    const bool is_ok = type == 0   ? copy_block()
                                       : type == 1 ? read_fixed_block()
                                       : type == 2 ? read_dynamic_block()
                                                   : false;
                    if (!is_ok) {
                        return false;
                    }
                }

                return !m_has_failed && m_size == m_output.size();
            }

            /** @brief Return the bytes behind the last used one. */
            [[nodiscard]] Span<const byte> get_rest() const { return m_data.subspan(m_position - m_bit_count / 8); }

        private:
            [[nodiscard]] u32 read_bits(u32 count) {
                while (m_bit_count < count) {
                    if (m_position == m_data.size()) {
                        m_has_failed = true;
                        return 0;
                    }

                    m_bits |= u64{get_u8(m_data, m_position++)} << m_bit_count;
                    m_bit_count += 8;
                }

                const u32 value = static_cast<u32>(m_bits & ((u64{1} << count) - 1));
                m_bits >>= count;
                m_bit_count -= count;
                return value;
            }

            /** @brief Read a symbol bit by bit. The codes of one length are consecutive numbers. */
            [[nodiscard]] u32 read_symbol(const Code& code) {
                i32 value = 0;
                i32 first = 0;
                i32 index = 0;
                for (u32 length = 1; length <= MAX_CODE_LENGTH; ++length) {
                    value |= static_cast<i32>(read_bits(1));
                    const i32 count = code.counts[length];
                    if (value - count < first) {
                        return code.symbols[index + (value - first)];
                    }

                    index += count;
                    first = (first + count) << 1;
                    value <<= 1;
                }

                m_has_failed = true;
                return 0;
            }

            [[nodiscard]] bool copy_block() {
                static_cast<void>(read_bits(m_bit_count % 8));
                const u32 size    = read_bits(16);
                const u32 inverse = read_bits(16);
                if (m_has_failed || size != (~inverse & 0xFFFF) || size > m_output.size() - m_size) {
                    return false;
                }

                for (u32 i = 0; i < size; ++i) {
                    m_output[m_size++] = static_cast<byte>(read_bits(8));
                }

                return !m_has_failed;
            }

            [[nodiscard]] bool read_fixed_block() {
                u8 lengths[288];
                for (u32 i = 0; i < 288; ++i) {
                    lengths[i] = static_cast<u8>(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
                }

                u8 distances[30];
                std::ranges::fill(distances, u8{5});
                Code symbols;
                Code offsets;
                return symbols.build(lengths) && offsets.build(distances) && read_symbols(symbols, offsets);
            }

            [[nodiscard]] bool read_dynamic_block() {
                constexpr u8 ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

                const u32 symbol_count   = read_bits(5) + 257;
                const u32 distance_count = read_bits(5) + 1;
                const u32 length_count   = read_bits(4) + 4;
                if (symbol_count > 286 || distance_count > 30) {
                    return false;
                }

                u8 lengths[286 + 30]{};
                for (u32 i = 0; i < length_count; ++i) {
                    lengths[ORDER[i]] = static_cast<u8>(read_bits(3));
                }

                Code code;
                if (!code.build(Span<const u8>(lengths, 19))) {
                    return false;
                }

                std::ranges::fill(lengths, u8{0});
                const u32 total = symbol_count + distance_count;
                for (u32 i = 0; i < total && !m_has_failed;) {
                    const u32 symbol = read_symbol(code);
                    if (symbol < 16) {
                        lengths[i++] = static_cast<u8>(symbol);
                        continue;
                    }

                    if (symbol == 16 && i == 0) {
                        return false;
                    }

                    const u8  value = symbol == 16 ? lengths[i - 1] : u8{0};
                    const u32 count = symbol == 16   ? 3 + read_bits(2)
                                      : symbol == 17 ? 3 + read_bits(3)
                                                     : 11 + read_bits(7);
                    if (count > total - i) {
                        return false;
                    }

                    std::fill_n(lengths + i, count, value);
                    i += count;
                }

                Code symbols;
                Code distances;
                return !m_has_failed && lengths[256] != 0 && symbols.build(Span<const u8>(lengths, symbol_count))
                       && distances.build(Span<const u8>(lengths + symbol_count, distance_count))
                       && read_symbols(symbols, distances);
            }

            [[nodiscard]] bool read_symbols(const Code& symbols, const Code& distances) {
                constexpr u16 LENGTHS[29]     = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
                constexpr u8  LENGTH_BITS[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
                constexpr u16 DISTANCES[30]   = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                                 33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                                 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
                while (!m_has_failed) {
                    const u32 symbol = read_symbol(symbols);
                    if (symbol < 256) {
                        if (m_size == m_output.size()) {
                            return false;
                        }

                        m_output[m_size++] = static_cast<byte>(symbol);
                        continue;
                    }

                    if (symbol == 256) {
                        return !m_has_failed;
                    }

                    if (symbol > 285) {
                        return false;
                    }

                    const u32 length = LENGTHS[symbol - 257] + read_bits(LENGTH_BITS[symbol - 257]);
                    const u32 index  = read_symbol(distances);
                    if (index >= 30) {
                        return false;
                    }

                    const u32 distance = DISTANCES[index] + read_bits(index < 4 ? 0 : index / 2 - 1);
                    if (m_has_failed || distance > m_size || length > m_output.size() - m_size) {
                        return false;
                    }

                    for (u32 i = 0; i < length; ++i, ++m_size) {
                        m_output[m_size] = m_output[m_size - distance];
                    }
                }

                return false;
            }

        private:
            Span<const byte> m_data;
            Span<byte>       m_output;
            usize            m_position   = 0;
            usize            m_size       = 0;
            u64              m_bits       = 0;
            u32              m_bit_count  = 0;
            bool             m_has_failed = false;
        };

        [[nodiscard]] u32 get_adler(Span<const byte> data) {
            constexpr u32 MODULUS = 65521;

            u32 a = 1;
            u32 b = 0;
            for (const byte value : data) {
                a = (a + std::to_integer<u32>(value)) % MODULUS;
                b = (b + a) % MODULUS;
            }

            return (b << 16) | a;
        }

    } // namespace

    bool inflate_zlib(Span<const byte> data, Span<byte> out_data) {
        if (data.size() < 6 || (get_u8(data, 0) & 15) != 8 || (get_u8(data, 1) & 32) != 0
            || (get_u8(data, 0) * 256 + get_u8(data, 1)) % 31 != 0) {
            return false;
        }

        Inflater inflater(data.subspan(2), out_data);
        if (!inflater.run()) {
            return false;
        }

        const Span<const byte> rest = inflater.get_rest();
        if (rest.size() < 4) {
            return false;
        }

        const u32 sum =
            (u32{get_u8(rest, 0)} << 24) | (u32{get_u8(rest, 1)} << 16) | (u32{get_u8(rest, 2)} << 8) | get_u8(rest, 3);
        return sum == get_adler(out_data);
    }

} // namespace wmoge::texture_tools::detail
