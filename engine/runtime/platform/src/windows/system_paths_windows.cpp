// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/system_paths.hpp>

#include "log_internal.hpp"
#include "windows/native_windows_internal.hpp"

#include <algorithm>

#include <combaseapi.h>
#include <shlobj_core.h>

namespace wmoge::platform {

    namespace {

        Result<StringView> write_path(std::wstring_view native, Span<char> buffer) noexcept {
            const bool is_root = native.size() <= 3;
            if (!is_root && native.back() == L'\\') {
                native.remove_suffix(1);
            }

            const auto result = native::from_wide(native, buffer);
            if (result) {
                std::ranges::replace(buffer.first(result.value().size()), '\\', '/');
            }

            return result;
        }

        Result<StringView> get_executable_folder(Span<char> buffer) noexcept {
            wchar_t     path[native::MAX_PATH_SIZE];
            const DWORD size = GetModuleFileNameW(nullptr, path, native::MAX_PATH_SIZE);
            if (size == 0) {
                return fail_native("Executable path query", GetLastError());
            }

            if (size == native::MAX_PATH_SIZE) {
                return StatusCode::OutOfCapacity;
            }

            const std::wstring_view file{path, size};
            return write_path(file.substr(0, file.rfind(L'\\') + 1), buffer);
        }

        Result<StringView> get_shell_folder(const KNOWNFOLDERID& id, Span<char> buffer) noexcept {
            wchar_t*      path   = nullptr;
            const HRESULT status = SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path);
            if (FAILED(status)) {
                CoTaskMemFree(path);
                return fail_native("Known folder query", status);
            }

            const auto result = write_path(path, buffer);
            CoTaskMemFree(path);
            return result;
        }

        Result<StringView> get_temporary_folder(Span<char> buffer) noexcept {
            wchar_t     path[native::MAX_PATH_SIZE];
            const DWORD size = GetTempPathW(native::MAX_PATH_SIZE, path);
            if (size == 0) {
                return fail_native("Temporary folder query", GetLastError());
            }

            if (size >= native::MAX_PATH_SIZE) {
                return StatusCode::OutOfCapacity;
            }

            return write_path({path, size}, buffer);
        }

    } // namespace

    Result<StringView> get_known_path(KnownFolder folder, Span<char> buffer) noexcept {
        switch (folder) {
            case KnownFolder::Executable:
                return get_executable_folder(buffer);
            case KnownFolder::UserData:
                return get_shell_folder(FOLDERID_RoamingAppData, buffer);
            case KnownFolder::UserCache:
                return get_shell_folder(FOLDERID_LocalAppData, buffer);
            case KnownFolder::Temporary:
                return get_temporary_folder(buffer);
        }

        return StatusCode::InvalidArgument;
    }

    Result<StringView> get_absolute_path(StringView path, Span<char> buffer) noexcept {
        if (path.empty() || path.find('\0') != StringView::npos) {
            return StatusCode::InvalidArgument;
        }

        wchar_t    wide[native::MAX_PATH_SIZE];
        const auto converted = native::to_wide(path, wide);
        if (!converted) {
            return converted.status();
        }

        wchar_t     absolute[native::MAX_PATH_SIZE];
        const DWORD size = GetFullPathNameW(wide, static_cast<DWORD>(native::MAX_PATH_SIZE), absolute, nullptr);
        if (size == 0) {
            return StatusCode::InvalidArgument;
        }

        if (size >= native::MAX_PATH_SIZE) {
            return StatusCode::OutOfCapacity;
        }

        return write_path({absolute, size}, buffer);
    }

} // namespace wmoge::platform
