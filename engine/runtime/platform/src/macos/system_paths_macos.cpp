// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/system_paths.hpp>

#include "log_internal.hpp"
#include "posix/system_paths_posix_internal.hpp"

#include <cerrno>
#include <cstdlib>

#include <limits.h>
#include <mach-o/dyld.h>

namespace wmoge::platform {

    namespace {

        Result<StringView> get_executable_folder(Span<char> buffer) noexcept {
            char path[PATH_MAX];
            u32  size = sizeof(path);
            if (_NSGetExecutablePath(path, &size) != 0) {
                return StatusCode::OutOfCapacity;
            }

            char resolved[PATH_MAX];
            if (realpath(path, resolved) == nullptr) {
                return fail_native("Executable path query", errno);
            }

            return native::write_executable_folder(resolved, buffer);
        }

    } // namespace

    Result<StringView> get_known_path(KnownFolder folder, Span<char> buffer) noexcept {
        switch (folder) {
            case KnownFolder::Executable:
                return get_executable_folder(buffer);
            case KnownFolder::UserData:
                return native::write_home_path("/Library/Application Support", buffer);
            case KnownFolder::UserCache:
                return native::write_home_path("/Library/Caches", buffer);
            case KnownFolder::Temporary: {
                const StringView path = native::get_path_variable("TMPDIR");
                return native::write_path(path.empty() ? StringView{"/tmp"} : path, {}, buffer);
            }
        }

        return StatusCode::InvalidArgument;
    }

} // namespace wmoge::platform
