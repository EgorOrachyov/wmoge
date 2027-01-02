// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/io/file_writer.hpp>

#include "file_table_internal.hpp"

#include <wmoge/core/assert.hpp>

#include <utility>

namespace wmoge::io {

    FileWriter::~FileWriter() {
        // Every failure was logged when it occurred.
        static_cast<void>(close());
    }

    FileWriter::FileWriter(FileWriter&& other) noexcept
        : m_table(std::exchange(other.m_table, nullptr)),
          m_file(std::exchange(other.m_file, nullptr)),
          m_status(std::exchange(other.m_status, Status{})) {}

    FileWriter& FileWriter::operator=(FileWriter&& other) noexcept {
        if (this != &other) {
            static_cast<void>(close());
            m_table  = std::exchange(other.m_table, nullptr);
            m_file   = std::exchange(other.m_file, nullptr);
            m_status = std::exchange(other.m_status, Status{});
        }

        return *this;
    }

    Status FileWriter::write(Span<const byte> data) noexcept {
        WG_VERIFY(m_file != nullptr, "The writer is closed");
        detail::check_blocking("write", m_file->path);
        if (m_status.is_ok()) {
            m_status = detail::report("write", m_file->path, native::write_file(m_file->native, data));
        }

        return m_status;
    }

    Status FileWriter::flush() noexcept {
        WG_VERIFY(m_file != nullptr, "The writer is closed");
        detail::check_blocking("flush", m_file->path);
        if (m_status.is_ok()) {
            m_status = detail::report("flush", m_file->path, native::flush_file(m_file->native));
        }

        return m_status;
    }

    Status FileWriter::close() noexcept {
        if (!m_file) {
            return StatusCode::Ok;
        }

        detail::check_blocking("close", m_file->path);
        const FixedString<MAX_PATH_SIZE> path    = m_file->path;
        const native::Outcome            outcome = m_table->close_writer(*std::exchange(m_file, nullptr));
        const Status                     closed  = detail::report("close", path, outcome);
        const Status                     first   = std::exchange(m_status, Status{});
        return first.is_error() ? first : closed;
    }

} // namespace wmoge::io
