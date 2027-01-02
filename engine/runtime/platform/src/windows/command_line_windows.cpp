// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/command_line.hpp>

#include "log_internal.hpp"
#include "windows/native_windows_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/try.hpp>

#include <cwchar>

#include <shellapi.h>

namespace wmoge::platform {

    namespace {

        /** @brief Releases the block returned by CommandLineToArgvW. */
        struct NativeArguments {
            NativeArguments() noexcept
                : values(CommandLineToArgvW(GetCommandLineW(), &count)) {}
            ~NativeArguments() { LocalFree(values); }

            NativeArguments(const NativeArguments&)            = delete;
            NativeArguments& operator=(const NativeArguments&) = delete;

            int       count = 0;
            wchar_t** values;
        };

    } // namespace

    Status CommandLine::initialize(int, const char* const*) noexcept {
        WG_VERIFY(m_arguments.empty(), "Initialize the command line once");

        const NativeArguments native;
        if (native.values == nullptr) {
            return fail_native("Command line conversion", GetLastError());
        }

        // One UTF-16 unit needs at most three UTF-8 bytes.
        const usize count      = static_cast<usize>(native.count);
        usize       text_bytes = 0;
        for (usize i = 0; i < count; ++i) {
            text_bytes += 3 * std::wcslen(native.values[i]) + 1;
        }

        WG_TRY(m_text.try_reserve(text_bytes, WG_ALLOC_META("command line text")));
        WG_TRY(m_arguments.try_reserve(count, WG_ALLOC_META("command line arguments")));
        m_text.resize(text_bytes);

        usize offset = 0;
        for (usize i = 0; i < count; ++i) {
            const auto argument = native::from_wide(native.values[i], m_text.as_span().subspan(offset));
            if (!argument) {
                m_arguments.clear();
                return argument.status();
            }

            m_arguments.push_back(argument.value());
            offset += argument.value().size() + 1;
        }

        return StatusCode::Ok;
    }

} // namespace wmoge::platform
