// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/command_line.hpp>

#include <wmoge/core/assert.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/platform/unicode.hpp>

namespace wmoge::platform {

    Status CommandLine::initialize(int argc, const char* const* argv) noexcept {
        WG_VERIFY(m_arguments.empty(), "Initialize the command line once");
        WG_VERIFY(argc >= 0);

        const usize count      = static_cast<usize>(argc);
        usize       text_bytes = 0;
        for (usize i = 0; i < count; ++i) {
            const StringView argument{argv[i]};
            if (!is_valid_utf8(argument)) {
                return StatusCode::InvalidArgument;
            }

            text_bytes += argument.size() + 1;
        }

        WG_TRY(m_text.try_reserve(text_bytes, WG_ALLOC_META("command line text")));
        WG_TRY(m_arguments.try_reserve(count, WG_ALLOC_META("command line arguments")));
        for (usize i = 0; i < count; ++i) {
            const StringView argument{argv[i]};
            const usize      offset = m_text.size();
            m_text.append({argument.data(), argument.size() + 1});
            m_arguments.push_back({m_text.data() + offset, argument.size()});
        }

        return StatusCode::Ok;
    }

} // namespace wmoge::platform
