// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/environment.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/io/path.hpp>

namespace wmoge::io::native {

    /** @brief Absolute native path in UTF-8 with forward slashes. */
    using NativePath = FixedString<MAX_PATH_SIZE>;

    using NativeFile = iptr;

    inline constexpr NativeFile INVALID_FILE = -1;

    /** @brief Status together with the OS error behind it. */
    struct Outcome {
        Status status;
        i64    error = 0;

        [[nodiscard]] bool is_ok() const noexcept { return status.is_ok(); }
    };

    /** @brief Per-thread object for waiting on positioned reads. */
    class ReadWaiter {
    public:
        ReadWaiter() noexcept;
        ~ReadWaiter();

        ReadWaiter(const ReadWaiter&)            = delete;
        ReadWaiter& operator=(const ReadWaiter&) = delete;

        [[nodiscard]] bool is_valid() const noexcept;
        [[nodiscard]] void* get_native() const noexcept { return m_native; }

    private:
        void* m_native = nullptr;
    };

    enum class CreateMode : u8 {
        CreateNew, ///< Fail if the file exists.
        Truncate,
        Append,
    };

    /** @brief Clean up an absolute folder path without a trailing slash. A file system root loses its only one. */
    Status normalize_folder(StringView folder, NativePath& out_folder) noexcept;

    Outcome open_file(const NativePath& path, NativeFile& out_file, u64& out_size) noexcept;
    Outcome create_file(const NativePath& path, CreateMode mode, NativeFile& out_file) noexcept;
    Outcome close_file(NativeFile file) noexcept;
    Outcome read_file(NativeFile file, u64 offset, Span<byte> destination, const ReadWaiter& waiter) noexcept;
    Outcome write_file(NativeFile file, Span<const byte> data) noexcept;
    Outcome flush_file(NativeFile file) noexcept;

    Outcome get_info(const NativePath& path, FileInfo& out_info) noexcept;

    /** @brief Visit all members with a valid UTF-8 name. */
    Outcome
    enumerate(const NativePath& path, void (*visitor)(void* context, const FolderEntry& entry), void* context) noexcept;

    /** @brief Create one folder. An existing folder is a success. */
    Outcome create_folder(const NativePath& path) noexcept;

    /** @brief Make the members of a folder durable where the OS supports it. */
    Outcome flush_folder(const NativePath& path) noexcept;

    /** @brief Rename and replace an existing file. Retry briefly while another program holds it. */
    Outcome rename(const NativePath& from, const NativePath& to, bool is_durable) noexcept;
    Outcome remove_file(const NativePath& path) noexcept;
    Outcome remove_folder(const NativePath& path) noexcept;

    /** @brief Read the stored spelling of the last segment. Only used where the file system may ignore case. */
    Outcome get_stored_name(const NativePath& path, FixedString<MAX_PATH_SIZE>& out_name) noexcept;

    [[nodiscard]] bool is_exists_error(i64 error) noexcept;
    [[nodiscard]] u64 get_process_id() noexcept;

} // namespace wmoge::io::native
