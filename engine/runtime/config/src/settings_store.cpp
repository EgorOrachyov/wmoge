// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/config/settings_store.hpp>

namespace wmoge::config {

    Status SettingsStore::initialize(const SettingsStoreDesc& desc) noexcept {
        return m_file.initialize({
            .path     = desc.path,
            .max_size = m_settings.get_max_player_text_size(),
            .owner    = &m_settings,
            .format   = [](const void* settings, Span<char> buffer) noexcept {
                return static_cast<const Settings*>(settings)->format_player_options(buffer);
            },
        });
    }

    Status SettingsStore::store(const schema::Type& type, const void* options) noexcept {
        return m_settings.change(type, options);
    }

} // namespace wmoge::config
