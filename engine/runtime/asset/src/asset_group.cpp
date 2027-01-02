// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/asset_group.hpp>

#include "asset_store_internal.hpp"

namespace wmoge::asset {

    Status AssetGroup::add(AssetIndex asset) noexcept {
        Status status;
        if (asset == AssetIndex::Invalid) {
            status = StatusCode::NotFound;
        } else {
            const auto entry = m_system.m_store->get_group_entries().try_emplace(
                detail::GroupEntry{.asset = detail::to_index(asset), .next = m_first}
            );
            if (entry) {
                m_first = entry;
            } else {
                status = StatusCode::OutOfCapacity;
            }
        }

        if (m_status) {
            m_status = status;
        }

        return status;
    }

    Status AssetGroup::request(Priority priority) noexcept {
        if (!m_status) {
            return m_status;
        }

        m_requested = true;
        for (auto handle = m_first; handle;) {
            detail::GroupEntry& entry = m_system.m_store->get_group_entries().get(handle);
            if (entry.is_retained) {
                m_system.m_store->raise_priority(entry.asset, priority);
            } else {
                entry.is_retained = true;
                m_system.m_store->retain(entry.asset, priority);
            }

            handle = entry.next;
        }

        return {};
    }

    void AssetGroup::release() noexcept {
        while (m_first) {
            const auto               handle = m_first;
            const detail::GroupEntry entry  = m_system.m_store->get_group_entries().get(handle);
            if (entry.is_retained) {
                m_system.m_store->release(entry.asset);
            }

            m_first = entry.next;
            m_system.m_store->get_group_entries().destroy(handle);
        }

        m_requested = false;
        m_status    = {};
    }

    AssetState AssetGroup::get_state() const noexcept {
        if (!m_requested) {
            return AssetState::Unloaded;
        }

        AssetState result = AssetState::Ready;
        for (auto handle = m_first; handle;) {
            const detail::GroupEntry& entry = m_system.m_store->get_group_entries().get(handle);
            const AssetState          state = m_system.get_state(static_cast<AssetIndex>(entry.asset));
            if (state == AssetState::Failed) {
                return state;
            }

            if (state != AssetState::Ready || !entry.is_retained) {
                result = AssetState::Loading;
            }

            handle = entry.next;
        }

        return result;
    }

    AssetIndex AssetGroup::get_failed_asset() const noexcept {
        for (auto handle = m_first; handle;) {
            const detail::GroupEntry& entry = m_system.m_store->get_group_entries().get(handle);
            const auto                asset = static_cast<AssetIndex>(entry.asset);
            if (entry.is_retained && m_system.get_state(asset) == AssetState::Failed) {
                return asset;
            }

            handle = entry.next;
        }

        return AssetIndex::Invalid;
    }

    Status AssetGroup::get_failure() const noexcept {
        const AssetIndex asset = get_failed_asset();
        return asset == AssetIndex::Invalid ? Status{} : m_system.m_store->get_record(asset).failure;
    }

} // namespace wmoge::asset
