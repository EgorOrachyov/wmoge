// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "windows/native_windows_internal.hpp"

#include <wmoge/platform/unicode.hpp>

namespace wmoge::platform::native {

    static_assert(sizeof(wchar_t) == sizeof(char16_t));

    Result<std::wstring_view> to_wide(StringView text, Span<wchar_t> buffer) noexcept {
        const auto result = convert_to_utf16(text, {reinterpret_cast<char16_t*>(buffer.data()), buffer.size()});
        if (!result) {
            return result.status();
        }

        return std::wstring_view{buffer.data(), result.value().size()};
    }

    Result<StringView> from_wide(std::wstring_view text, Span<char> buffer) noexcept {
        return convert_to_utf8({reinterpret_cast<const char16_t*>(text.data()), text.size()}, buffer);
    }

} // namespace wmoge::platform::native
