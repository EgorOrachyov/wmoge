// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/assert.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/schema/schema.hpp>

#include <bit>
#include <cstring>
#include <limits>

namespace wmoge::save::detail {

    static_assert(std::endian::native == std::endian::little, "Save files are little-endian");

    /** @brief Type of a stored value. The numbers are part of the file format and never change. */
    enum class Tag : u8 {
        Empty    = 0, ///< Optional value without contents.
        Bool     = 1,
        I8       = 2,
        I16      = 3,
        I32      = 4,
        I64      = 5,
        U8       = 6,
        U16      = 7,
        U32      = 8,
        U64      = 9,
        F32      = 10,
        F64      = 11,
        Enum     = 12, ///< Hash of the value name.
        Flags    = 13, ///< Count, then the hashes of the names of all set bits.
        StringId = 14,
        Uuid     = 15,
        Asset    = 16, ///< UUID.
        Math     = 17, ///< Tag of the numbers, their count as one byte, then the numbers.
        Text     = 18, ///< Size, then UTF-8.
        Bytes    = 19, ///< Size, then the bytes.
        Struct   = 20, ///< Size, then fields until the end, each with the hash of its name and a value.
        Array    = 21, ///< Size of the rest, count, then values.
    };

    /** @brief Return the bytes of a number, or zero for all other types. */
    [[nodiscard]] constexpr u32 get_number_size(Tag tag) noexcept {
        switch (tag) {
            case Tag::I8:
            case Tag::U8:
                return 1;
            case Tag::I16:
            case Tag::U16:
                return 2;
            case Tag::I32:
            case Tag::U32:
            case Tag::F32:
                return 4;
            case Tag::I64:
            case Tag::U64:
            case Tag::F64:
                return 8;
            default:
                return 0;
        }
    }

    /** @brief Return the tag of a number. */
    [[nodiscard]] constexpr Tag get_number_tag(schema::SaveKind kind, u32 size) noexcept {
        if (kind == schema::SaveKind::Float) {
            return size == 4 ? Tag::F32 : Tag::F64;
        }

        const u32 index = static_cast<u32>(std::countr_zero(size));
        return static_cast<Tag>(static_cast<u32>(kind == schema::SaveKind::Signed ? Tag::I8 : Tag::U8) + index);
    }

    [[nodiscard]] constexpr bool is_signed_number(Tag tag) noexcept {
        return tag >= Tag::I8 && tag <= Tag::I64;
    }

    [[nodiscard]] constexpr bool is_float(Tag tag) noexcept {
        return tag == Tag::F32 || tag == Tag::F64;
    }

    /** @brief Whether the value contains neither references nor arrays outside of it. */
    [[nodiscard]] inline bool is_plain(const schema::SaveValue& value) noexcept {
        switch (value.kind) {
            case schema::SaveKind::Asset:
            case schema::SaveKind::String:
            case schema::SaveKind::Array:
                return false;
            case schema::SaveKind::Struct:
                return !value.table->has_arrays && !value.table->has_assets;
            case schema::SaveKind::FixedArray:
            case schema::SaveKind::Optional:
                return is_plain(*value.element);
            default:
                return true;
        }
    }

    template<typename T>
    [[nodiscard]] T load(const byte* source) noexcept {
        T value;
        std::memcpy(static_cast<void*>(&value), source, sizeof(T));
        return value;
    }

    template<typename T>
    void store(byte* target, const T& value) noexcept {
        std::memcpy(target, static_cast<const void*>(&value), sizeof(T));
    }

    /** @brief Return the offset of a cooked array to its elements. Both lie in one block, the elements behind. */
    [[nodiscard]] inline u32 get_offset(const byte* array, const void* elements) noexcept {
        const auto offset = static_cast<const byte*>(elements) - array;
        WG_VERIFY(offset > 0 && offset <= std::numeric_limits<u32>::max(), "Arrays must follow their struct");
        return static_cast<u32>(offset);
    }

} // namespace wmoge::save::detail
