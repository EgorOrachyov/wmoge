// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_system.hpp>
#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/schema/schema.hpp>

namespace wmoge::asset {

    /**
     * @brief Keeps a set of assets loaded together with their ordinary dependencies.
     *
     * The first failure of `add` stays and is returned by `request`, so callers may check only once.
     *
     * @par Lifetime
     * Destroy or release every group before the asset system shuts down. Use from the main thread only.
     */
    class AssetGroup {
    public:
        explicit AssetGroup(AssetSystem& system) noexcept
            : m_system(system) {}
        ~AssetGroup() { release(); }

        AssetGroup(const AssetGroup&)            = delete;
        AssetGroup& operator=(const AssetGroup&) = delete;

        /** @brief Add an asset without loading it. Return NotFound for an unknown asset. */
        WG_ENGINE_API Status add(AssetIndex asset) noexcept;
        Status add(AssetId id) noexcept { return add(m_system.find(id)); }
        Status add(StringId name) noexcept { return add(m_system.find(name)); }

        /** @brief Add the target of a handle or reference. A null one adds nothing. */
        template<typename T>
        Status add(Handle<T> handle) noexcept {
            return handle ? add(m_system.find(handle)) : Status{};
        }

        template<typename T>
        Status add(const schema::AssetRef<T>& reference) noexcept {
            return add(reference.handle());
        }

        /** @brief Load all added assets. Call it again after adding more or to raise the priority. */
        WG_ENGINE_API Status request(Priority priority = Priority::Normal) noexcept;

        /** @brief Let go of all assets and forget them. Loads that only this group needs are canceled. */
        WG_ENGINE_API void release() noexcept;

        /**
         * @brief Return Ready once all requested assets are, Failed if any failed and Loading otherwise.
         * A group without a request is Unloaded.
         */
        [[nodiscard]] WG_ENGINE_API AssetState get_state() const noexcept;

        /** @brief Return the first asset that failed, or Invalid. `AssetSystem::format_failure` describes it. */
        [[nodiscard]] WG_ENGINE_API AssetIndex get_failed_asset() const noexcept;

        /** @brief Return the status of the first cause, or Ok if nothing failed. */
        [[nodiscard]] WG_ENGINE_API Status get_failure() const noexcept;

    private:
        AssetSystem&               m_system;
        Handle<detail::GroupEntry> m_first; ///< Newest entry of the group.
        bool                       m_requested = false;
        Status                     m_status;
    };

} // namespace wmoge::asset
