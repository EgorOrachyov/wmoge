// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/system_paths.hpp>

#include "log_internal.hpp"
#include "posix/system_paths_posix_internal.hpp"

#include <cerrno>

#include <unistd.h>

namespace wmoge::platform {

    namespace {

        Result<StringView> get_executable_folder(Span<char> buffer) noexcept {
            char       path[1025];
            const auto size = readlink("/proc/self/exe", path, sizeof(path));
            if (size < 0) {
                return fail_native("Executable path query", errno);
            }

            if (static_cast<usize>(size) == sizeof(path)) {
                return StatusCode::OutOfCapacity;
            }

            return native::write_executable_folder({path, static_cast<usize>(size)}, buffer);
        }

        Result<StringView> get_user_folder(const char* variable, StringView fallback, Span<char> buffer) noexcept {
            const StringView path = native::get_path_variable(variable);
            return path.empty() ? native::write_home_path(fallback, buffer) : native::write_path(path, {}, buffer);
        }

    } // namespace

    Result<StringView> get_known_path(KnownFolder folder, Span<char> buffer) noexcept {
        switch (folder) {
            case KnownFolder::Executable:
                return get_executable_folder(buffer);
            case KnownFolder::UserData:
                return get_user_folder("XDG_DATA_HOME", "/.local/share", buffer);
            case KnownFolder::UserCache:
                return get_user_folder("XDG_CACHE_HOME", "/.cache", buffer);
            case KnownFolder::Temporary: {
                const StringView path = native::get_path_variable("TMPDIR");
                return native::write_path(path.empty() ? StringView{"/tmp"} : path, {}, buffer);
            }
        }

        return StatusCode::InvalidArgument;
    }

} // namespace wmoge::platform
