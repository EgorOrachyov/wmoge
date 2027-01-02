// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/loader_registry.hpp>

namespace wmoge::asset {

    Status LoaderRegistry::add(StringId type, AssetLoader& loader) noexcept {
        return add_entry({.type = type, .loader = &loader});
    }

    Status LoaderRegistry::add_data(StringId type) noexcept {
        return add_entry({.type = type});
    }

    const LoaderRegistry::Entry* LoaderRegistry::find(StringId type) const noexcept {
        for (const Entry& entry : m_entries) {
            if (entry.type == type) {
                return &entry;
            }
        }

        return nullptr;
    }

    Status LoaderRegistry::add_entry(const Entry& entry) noexcept {
        if (!entry.type || find(entry.type)) {
            return StatusCode::InvalidArgument;
        }

        return m_entries.try_push_back(entry) ? StatusCode::Ok : StatusCode::OutOfCapacity;
    }

} // namespace wmoge::asset
