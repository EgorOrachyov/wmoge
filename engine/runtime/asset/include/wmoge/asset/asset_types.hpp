// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/handle.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/core/uuid.hpp>

#include <bit>

namespace wmoge::asset {

    struct Asset;

    /** @brief Permanent identity of an asset. */
    using AssetId = PersistentId<Asset>;

    /** @brief Position of an asset in the manifest. Valid as long as the asset system uses its source. */
    enum class AssetIndex : u32 {
        Invalid = 0xFFFF'FFFFu,
    };

    /** @brief Handle to a runtime object whose type is known only to its loader. */
    struct RawHandle {
        u64 bits = 0; ///< Result of `Handle::hash`. Zero is null.

        constexpr bool operator==(const RawHandle&) const noexcept = default;
        constexpr explicit operator bool() const noexcept { return bits != 0; }
    };

    template<typename T>
    [[nodiscard]] constexpr RawHandle to_raw_handle(Handle<T> handle) noexcept {
        return {handle.hash()};
    }

    /** @brief Restore a typed handle. The caller knows the type of the object. */
    template<typename T>
    [[nodiscard]] constexpr Handle<T> to_handle(RawHandle handle) noexcept {
        return std::bit_cast<Handle<T>>(handle.bits);
    }

    enum class AssetState : u8 {
        Unloaded, ///< Not in memory.
        Loading,  ///< Requested, but not usable yet.
        Ready,    ///< Usable together with all ordinary dependencies, at least with their base parts.
        Failed,   ///< The asset or one of its dependencies could not be loaded.
    };

} // namespace wmoge::asset
