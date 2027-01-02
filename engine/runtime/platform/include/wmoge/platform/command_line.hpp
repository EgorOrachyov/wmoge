// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>

namespace wmoge::platform {

    /** @brief Owns UTF-8 process arguments. The allocator outlives it. */
    class CommandLine {
    public:
        explicit CommandLine(Allocator& allocator) noexcept
            : m_text(allocator),
              m_arguments(allocator) {}

        /**
         * @brief Copy the arguments of main once. Windows ignores them and converts its native command line.
         * Malformed Unicode yields InvalidArgument.
         */
        WG_ENGINE_API Status initialize(int argc, const char* const* argv) noexcept;

        /** @brief All arguments, starting with the program name. Terminated and valid for the object lifetime. */
        [[nodiscard]] Span<const StringView> arguments() const noexcept { return m_arguments.as_span(); }

    private:
        Array<char>       m_text;
        Array<StringView> m_arguments;
    };

} // namespace wmoge::platform
