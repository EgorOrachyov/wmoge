// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/texture_tools/image.hpp>

#include <algorithm>
#include <cstring>
#include <memory>

// Limits the format and size of files. Implementation details stay in this file.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_ONLY_HDR
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_MAX_DIMENSIONS 16384
#include <stb_image.hpp>

namespace wmoge::texture_tools {

    namespace {

        /** @brief Gives a file to the library and notices when it needs more than the file has, which it ignores. */
        class FileStream {
        public:
            explicit FileStream(Span<const byte> data)
                : m_data(data) {}

            [[nodiscard]] bool is_cut_off() const { return m_is_cut_off; }

            [[nodiscard]] static stbi_io_callbacks get_callbacks() {
                return {
                    .read = [](void* stream,
                               char* out_data,
                               int   size) { return static_cast<FileStream*>(stream)->read(out_data, size); },
                    .skip = [](void* stream, int size) { static_cast<FileStream*>(stream)->skip(size); },
                    .eof  = [](void* stream) { return static_cast<FileStream*>(stream)->m_data.empty() ? 1 : 0; },
                };
            }

        private:
            [[nodiscard]] int read(char* out_data, int size) {
                // The first call fills the buffer of the library. Later ones into it may get less than they ask for.
                if (m_buffer == nullptr) {
                    m_buffer = out_data;
                }

                const usize count = std::min(static_cast<usize>(size), m_data.size());
                m_is_cut_off = m_is_cut_off || (out_data == m_buffer ? count == 0 : count < static_cast<usize>(size));
                std::memcpy(out_data, m_data.data(), count);
                m_data = m_data.subspan(count);
                return static_cast<int>(count);
            }

            void skip(int size) {
                const usize count = std::min(static_cast<usize>(size), m_data.size());
                m_is_cut_off      = m_is_cut_off || count < static_cast<usize>(size);
                m_data            = m_data.subspan(count);
            }

            Span<const byte> m_data;
            const char*      m_buffer     = nullptr;
            bool             m_is_cut_off = false;
        };

        struct FreePixels {
            void operator()(void* pixels) const { stbi_image_free(pixels); }
        };

        template<typename T>
        using Pixels = std::unique_ptr<T, FreePixels>;

        [[nodiscard]] u32 get_u32(Span<const byte> data) {
            u32 value = 0;
            for (usize i = 0; i < 4; ++i) {
                value = (value << 8) | std::to_integer<u32>(data[i]);
            }

            return value;
        }

        /** @brief Check all chunks up to the last one, because the library ignores their checksums. */
        [[nodiscard]] bool has_valid_checksums(Span<const byte> png) {
            u32 table[256];
            for (u32 i = 0; i < 256; ++i) {
                table[i] = i;
                for (u32 bit = 0; bit < 8; ++bit) {
                    table[i] = (table[i] >> 1) ^ ((table[i] & 1) != 0 ? 0xEDB8'8320u : 0u);
                }
            }

            for (Span<const byte> rest = png.subspan(8); rest.size() >= 12;) {
                const usize size = get_u32(rest);
                if (size > rest.size() - 12) {
                    return false;
                }

                // The checksum covers the name and the data of a chunk.
                const Span<const byte> chunk = rest.subspan(4, size + 4);
                u32                    crc   = ~0u;
                for (const byte value : chunk) {
                    crc = (crc >> 8) ^ table[(crc ^ std::to_integer<u32>(value)) & 255u];
                }

                if (~crc != get_u32(rest.subspan(size + 8))) {
                    return false;
                }

                if (std::memcmp(chunk.data(), "IEND", 4) == 0) {
                    return true;
                }

                rest = rest.subspan(size + 12);
            }

            return false;
        }

        /** @brief Copy the pixels of the library, which always has four channels. */
        template<typename T>
        void copy_pixels(const T* pixels, f32 scale, Image& out_image) {
            out_image.pixels.resize(usize{out_image.width} * out_image.height);
            for (Vec4& pixel : out_image.pixels) {
                pixel = Vec4(
                            static_cast<f32>(pixels[0]),
                            static_cast<f32>(pixels[1]),
                            static_cast<f32>(pixels[2]),
                            static_cast<f32>(pixels[3])
                        )
                        * scale;
                pixels += 4;
            }
        }

    } // namespace

    bool is_image_extension(StringView extension) {
        return extension == "png" || extension == "jpg" || extension == "jpeg" || extension == "tga"
               || extension == "hdr";
    }

    bool read_image(Span<const byte> file, StringView extension, Image& out_image, std::string& out_error) {
        const auto starts_with = [&](StringView start) {
            return file.size() >= start.size() && std::memcmp(file.data(), start.data(), start.size()) == 0;
        };
        const bool is_png = starts_with("\x89PNG\r\n\x1A\n");
        const bool is_hdr = starts_with("#?");
        const bool is_tga = !is_png && !is_hdr && !starts_with("\xFF\xD8") && extension == "tga";
        if (!is_png && !is_hdr && !is_tga && !starts_with("\xFF\xD8")) {
            out_error = "the file is no PNG, JPEG, TGA or HDR image";
            return false;
        }

        if (is_png && !has_valid_checksums(file)) {
            out_error = "the PNG file is damaged";
            return false;
        }

        constexpr usize         PNG_BITS_OFFSET = 24;
        const bool              is_16_bit       = is_png && std::to_integer<u32>(file[PNG_BITS_OFFSET]) == 16;
        const stbi_io_callbacks callbacks       = FileStream::get_callbacks();
        FileStream              stream(file);
        int                     width    = 0;
        int                     height   = 0;
        int                     channels = 0;
        Pixels<f32>             floats;
        Pixels<stbi_us>         words;
        Pixels<stbi_uc>         bytes;
        if (is_hdr) {
            floats.reset(stbi_loadf_from_callbacks(&callbacks, &stream, &width, &height, &channels, 4));
        } else if (is_16_bit) {
            words.reset(stbi_load_16_from_callbacks(&callbacks, &stream, &width, &height, &channels, 4));
        } else {
            bytes.reset(stbi_load_from_callbacks(&callbacks, &stream, &width, &height, &channels, 4));
        }

        if (stream.is_cut_off()) {
            out_error = "the image file is cut off";
            return false;
        }

        if (!floats && !words && !bytes) {
            out_error = std::string("the image cannot be read: ") + stbi_failure_reason();
            return false;
        }

        if (width <= 0 || height <= 0) {
            out_error = "the image has no pixels";
            return false;
        }

        Image image{
            .width     = static_cast<u32>(width),
            .height    = static_cast<u32>(height),
            .has_alpha = channels == 2 || channels == 4,
            .is_linear = is_hdr,
        };
        if (floats) {
            copy_pixels(floats.get(), 1.0f, image);
        } else if (words) {
            copy_pixels(words.get(), 1.0f / 65535.0f, image);
        } else {
            copy_pixels(bytes.get(), 1.0f / 255.0f, image);
        }

        // The library ignores that the rows of a TGA file can start on the right.
        if (is_tga && (std::to_integer<u32>(file[17]) & 16) != 0) {
            for (u32 y = 0; y < image.height; ++y) {
                const auto row = image.pixels.begin() + static_cast<std::ptrdiff_t>(usize{y} * image.width);
                std::reverse(row, row + static_cast<std::ptrdiff_t>(image.width));
            }
        }

        out_image = std::move(image);
        out_error.clear();
        return true;
    }

} // namespace wmoge::texture_tools
