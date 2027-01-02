// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/plugin/plugin_context.hpp>

#include <wmoge/core/assert.hpp>

namespace wmoge::plugin {

    void* PluginContext::find(StringId id) const noexcept {
        for (const Offer& offer : m_offers) {
            if (offer.id == id) {
                return offer.object;
            }
        }

        return nullptr;
    }

    void PluginContext::offer(StringId id, void* object) noexcept {
        WG_VERIFY(find(id) == nullptr, "The object is already offered");
        m_offers.push_back({id, object});
    }

} // namespace wmoge::plugin
