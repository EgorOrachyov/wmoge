// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "posix/system_paths_posix_internal.hpp"

#include "log_internal.hpp"

#include <wmoge/platform/unicode.hpp>

#include <algorithm>
#include <cstdlib>

namespace wmoge::platform::native {

    Result<StringView> write_path(StringView base, StringView suffix, Span<char> buffer) noexcept {
        while (base.ends_with('/') && (base.size() > 1 || !suffix.empty())) {
            base.remove_suffix(1);
        }

        if (!is_valid_utf8(base)) {
            return StatusCode::InvalidArgument;
        }

        const usize size = base.size() + suffix.size();
        if (size >= buffer.size()) {
            return StatusCode::OutOfCapacity;
        }

        const auto end = std::ranges::copy(base, buffer.begin()).out;
        std::ranges::copy(suffix, end);
        buffer[size] = '\0';
        return StringView{buffer.data(), size};
    }

    Result<StringView> write_home_path(StringView suffix, Span<char> buffer) noexcept {
        const StringView home = get_path_variable("HOME");
        if (home.empty()) {
            WG_LOG_ERROR(LOG_PLATFORM, "HOME does not hold an absolute path");
            return StatusCode::SystemError;
        }

        return write_path(home, suffix, buffer);
    }

    StringView get_path_variable(const char* name) noexcept {
        const char*      value = std::getenv(name);
        const StringView path  = value != nullptr ? StringView{value} : StringView{};
        return path.starts_with('/') ? path : StringView{};
    }

    Result<StringView> write_executable_folder(StringView executable, Span<char> buffer) noexcept {
        return write_path(executable.substr(0, executable.rfind('/') + 1), {}, buffer);
    }

} // namespace wmoge::platform::native
