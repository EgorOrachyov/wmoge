// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/config/player_file.hpp>
#include <wmoge/config/settings.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>

namespace wmoge::io {
    class AsyncIo;
} // namespace wmoge::io

namespace wmoge::config {

    struct SettingsStoreDesc {
        MemoryDomainId memory_domain = 0;                    ///< Charged for all storage of the store.
        StringView     path          = "user:/settings.cfg"; ///< File of the player layer. Copied.
    };

    /**
     * @brief Changes and saves the options of the player. Nothing is allocated after initialization.
     * @par Thread safety
     * Use only the main thread.
     */
    class SettingsStore {
    public:
        SettingsStore(Settings& settings, io::AsyncIo& async_io, MemoryDomainId memory_domain = 0) noexcept
            : m_settings(settings),
              m_allocator(memory_domain),
              m_file(async_io, m_allocator) {}
        ~SettingsStore() { shutdown(); }

        SettingsStore(const SettingsStore&)            = delete;
        SettingsStore& operator=(const SettingsStore&) = delete;

        /** @brief Reserve all storage. The memory domain is fixed by the constructor. */
        WG_ENGINE_API Status initialize(const SettingsStoreDesc& desc) noexcept;

        /** @brief Wait for a running write and perform an outstanding one. */
        void shutdown() noexcept { m_file.shutdown(); }

        /**
         * @brief Accept the changed `user` fields of a settings struct. The owning service applies them separately.
         * Return InvalidArgument without any change if a value is invalid or another field differs.
         */
        template<typename T>
        [[nodiscard]] Status store(const T& options) noexcept {
            return store(schema::type_of<T>(), &options);
        }

        /** @brief Replace the file without blocking. During a write, request one more afterwards. */
        void save() noexcept { m_file.save(); }

        /**
         * @brief Collect the result of a finished write and start an outstanding one. Call once per frame.
         * Without a free IO request the write stays outstanding.
         */
        void update() noexcept { m_file.update(); }

        /** @brief Whether a write is running or outstanding, as of the last update. */
        [[nodiscard]] bool is_saving() const noexcept { return m_file.is_saving(); }

        /** @brief Return the result of the last finished write. Failures are logged. */
        [[nodiscard]] Status get_save_status() const noexcept { return m_file.get_save_status(); }

    private:
        [[nodiscard]] WG_ENGINE_API Status store(const schema::Type& type, const void* options) noexcept;

    private:
        Settings&       m_settings;
        SystemAllocator m_allocator;
        PlayerFile      m_file;
    };

} // namespace wmoge::config
