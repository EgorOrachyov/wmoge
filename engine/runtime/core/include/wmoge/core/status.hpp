// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

#include <type_traits>

namespace wmoge {
    /** @brief Common operation outcomes. Only zero indicates success. */
    enum class StatusCode : u32 {
        Ok = 0,
        OutOfMemory,
        OutOfCapacity,
        Overflow,
        InvalidArgument,
        SystemError,     ///< The OS refused the operation.
        Cancelled,       ///< The owner withdrew the operation before it finished.
        VersionMismatch, ///< Stored data uses an unknown or unsupported format.
        CorruptData,     ///< Stored data is damaged or inconsistent.
        NotFound,        ///< The requested item does not exist. Often an ordinary result.
        AccessDenied,    ///< Permissions or another user of the item forbid the operation.
        EndOfData,       ///< The data ended before the request was satisfied.
        DiskFull,        ///< The device or quota has no space left.
        Unsupported,     ///< The hardware or backend lacks the requested feature.
        DeviceLost,      ///< The GPU stopped working. It does not recover.
    };

    /** @brief Returns a static diagnostic name or "Unknown" for an unrecognized code. */
    [[nodiscard]] WG_ENGINE_API StringView to_string(StatusCode code) noexcept;

    /** @brief Outcome of a fallible operation with no payload. */
    class [[nodiscard]] Status {
    public:
        constexpr Status() noexcept = default;

        constexpr Status(StatusCode code) noexcept
            : m_code(code) {}

        constexpr bool operator==(const Status&) const noexcept = default;

        constexpr explicit operator bool() const noexcept { return is_ok(); }
        [[nodiscard]] constexpr StatusCode get_code() const noexcept { return m_code; }
        [[nodiscard]] constexpr bool is_ok() const noexcept { return m_code == StatusCode::Ok; }
        [[nodiscard]] constexpr bool is_error() const noexcept { return !is_ok(); }

    private:
        StatusCode m_code = StatusCode::Ok;
    };

    static_assert(sizeof(Status) == 4 && std::is_standard_layout_v<Status> && std::is_trivially_copyable_v<Status>);
} // namespace wmoge
