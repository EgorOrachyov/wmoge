// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/dynamic_library.hpp>

#include "log_internal.hpp"
#include "windows/native_windows_internal.hpp"

#include <algorithm>

namespace wmoge::platform {

    namespace {

        bool is_separator(char c) noexcept {
            return c == '/' || c == '\\';
        }

        bool is_absolute(StringView path) noexcept {
            const bool has_drive = path.size() > 2 && path[1] == ':' && is_separator(path[2]);
            const bool is_share  = path.size() > 2 && is_separator(path[0]) && is_separator(path[1]);
            return has_drive || is_share;
        }

    } // namespace

    Result<DynamicLibrary> DynamicLibrary::load(StringView path) noexcept {
        if (!is_absolute(path) || path.find('\0') != StringView::npos) {
            return StatusCode::InvalidArgument;
        }

        wchar_t    buffer[native::MAX_PATH_SIZE];
        const auto native_path = native::to_wide(path, buffer);
        if (!native_path) {
            return native_path.status();
        }

        // The restricted search accepts only backslashes.
        std::ranges::replace(Span<wchar_t>{buffer, native_path.value().size()}, L'/', L'\\');

        DWORD previous_mode = 0;
        SetThreadErrorMode(SEM_FAILCRITICALERRORS, &previous_mode);
        const HMODULE library =
            LoadLibraryExW(buffer, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        const DWORD error = GetLastError();
        SetThreadErrorMode(previous_mode, nullptr);
        if (library == nullptr) {
            WG_LOG_ERROR(LOG_PLATFORM, "Loading library '{}' failed with native error {}", path, error);
            return GetFileAttributesW(buffer) == INVALID_FILE_ATTRIBUTES ? StatusCode::NotFound
                                                                         : StatusCode::SystemError;
        }

        return DynamicLibrary{library};
    }

    DynamicLibrary::~DynamicLibrary() {
        if (m_native != nullptr) {
            FreeLibrary(static_cast<HMODULE>(m_native));
        }
    }

    void* DynamicLibrary::find_symbol(const char* name) const noexcept {
        return m_native != nullptr ? reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(m_native), name))
                                   : nullptr;
    }

} // namespace wmoge::platform
