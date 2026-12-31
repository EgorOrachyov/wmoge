// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/config/settings_store.hpp>

#include "log_internal.hpp"

#include <wmoge/core/memory/memory_utils.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/async_io.hpp>

#include <algorithm>
#include <thread>

namespace wmoge::config {

    Status SettingsStore::initialize(const SettingsStoreDesc& desc) noexcept {
        WG_VERIFY(m_text.empty(), "The settings store is already initialized");
        if (!io::is_valid_path(desc.path)) {
            return StatusCode::InvalidArgument;
        }

        m_path.assign(desc.path);
        WG_TRY(m_queue.initialize({.allocator = m_allocator, .capacity = 1}));

        const usize size = std::max<usize>(m_settings.get_max_player_text_size(), 1);
        char* const text = try_allocate_storage<char>(m_allocator, size, WG_ALLOC_META("settings text"));
        if (!text) {
            return StatusCode::OutOfMemory;
        }

        m_text = {text, size};
        return StatusCode::Ok;
    }

    void SettingsStore::shutdown() noexcept {
        const auto wait = [this] { m_queue.drain([this](const io::Completion& completion) { finish(completion); }); };
        wait();
        while (m_outstanding) {
            write();
            wait();
            if (m_outstanding) {
                std::this_thread::yield();
            }
        }

        m_allocator.deallocate(m_text.data());
        m_text = {};
    }

    Status SettingsStore::store(const schema::Type& type, const void* options) noexcept {
        return m_settings.change(type, options);
    }

    void SettingsStore::save() noexcept {
        WG_VERIFY(!m_text.empty(), "The settings store is not initialized");
        m_outstanding = true;
        update();
    }

    void SettingsStore::update() noexcept {
        io::Completion completion;
        if (m_writing && m_queue.poll({&completion, 1})) {
            finish(completion);
        }

        if (m_outstanding && !m_writing) {
            write();
        }
    }

    void SettingsStore::write() noexcept {
        m_outstanding           = false;
        const StringView text   = m_settings.format_player_options(m_text);
        const Status     status = m_async_io.submit(
            io::WriteFileDesc{
                .path  = m_path,
                .data  = std::as_bytes(Span<const char>(text.data(), text.size())),
                .queue = &m_queue,
            }
        );
        if (status == StatusCode::OutOfCapacity) {
            m_outstanding = true; // Other requests use all slots. The next update tries again.
            return;
        }

        if (status.is_error()) {
            WG_LOG_ERROR(LOG_CONFIG, "cannot save {}: {}", m_path, status);
            m_save_status = status;
            return;
        }

        m_writing = true;
    }

    void SettingsStore::finish(const io::Completion& completion) noexcept {
        m_writing     = false;
        m_save_status = completion.status;
        if (completion.status.is_error()) {
            WG_LOG_ERROR(LOG_CONFIG, "cannot save {}: {}", m_path, completion.status);
        }
    }

} // namespace wmoge::config
