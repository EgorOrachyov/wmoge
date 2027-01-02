// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_loader.hpp>
#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/schema/schema.hpp>

namespace wmoge::asset {

    /**
     * @brief Asset types with their loaders. Register during initialization, before the first request.
     * Registration fails with InvalidArgument for duplicate types and with OutOfCapacity when full.
     */
    class LoaderRegistry {
    public:
        static constexpr usize MAX_TYPES = 256;

        struct Entry {
            StringId     type;             ///< Full schema name of the asset type.
            AssetLoader* loader = nullptr; ///< Null for assets that consist of their description.
        };

        LoaderRegistry() noexcept = default;

        LoaderRegistry(const LoaderRegistry&)            = delete;
        LoaderRegistry& operator=(const LoaderRegistry&) = delete;

        /** @brief Let a loader create the objects of a type. It must outlive the asset system. */
        WG_ENGINE_API Status add(StringId type, AssetLoader& loader) noexcept;

        /** @brief Register a type without a runtime object. Its handle leads to the description. */
        WG_ENGINE_API Status add_data(StringId type) noexcept;

        template<typename T>
        Status add(AssetLoader& loader) noexcept {
            return add(schema::AssetTraits<T>::TYPE, loader);
        }

        template<typename T>
        Status add_data() noexcept {
            return add_data(schema::AssetTraits<T>::TYPE);
        }

        /** @brief Return the entry of a type, or null if it is unknown. */
        [[nodiscard]] WG_ENGINE_API const Entry* find(StringId type) const noexcept;

    private:
        Status add_entry(const Entry& entry) noexcept;

    private:
        FixedArray<Entry, MAX_TYPES> m_entries;
    };

} // namespace wmoge::asset
