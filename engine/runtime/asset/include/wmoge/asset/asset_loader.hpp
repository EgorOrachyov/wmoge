// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_types.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge {

    class ScratchAllocator;

} // namespace wmoge

namespace wmoge::asset {

    class AssetSystem;

    /**
     * @brief One part to load. All memory is borrowed for the duration of the call, except the description.
     * The part stays valid while `finish` is pending, until `trim` or `unload` stops the load.
     */
    struct LoadContext {
        RawHandle         handle;
        AssetIndex        asset       = AssetIndex::Invalid;
        const void*       description = nullptr; ///< Cooked description with resolved handles, valid until `unload`.
        Span<const byte>  part;                  ///< Base part or level, aligned to 64 bytes. Empty if there is none.
        u32               level   = 0;           ///< Zero for the base part.
        ScratchAllocator* scratch = nullptr;     ///< Temporary memory in `prepare`, null in `finish`.
        AssetSystem*      system  = nullptr;     ///< For lookups in `finish`, null in `prepare`.

        /** @brief Return the description as the type that belongs to the loader. */
        template<typename Desc>
        [[nodiscard]] const Desc& get_description() const noexcept {
            return *static_cast<const Desc*>(description);
        }
    };

    enum class LoadStep : u8 {
        Done,
        Pending, ///< Call `finish` again in the next frame.
    };

    /**
     * @brief Creates and removes the runtime objects of one asset type.
     *
     * Slots are reserved before loading and stay reserved while anything refers to the asset, so a slot can be loaded
     * and unloaded several times. `prepare` runs at most once at a time for a slot and must touch only that slot.
     */
    class AssetLoader {
    public:
        virtual ~AssetLoader() = default;

        /** @brief Reserve an empty slot. Return null if none is free. */
        [[nodiscard]] virtual RawHandle reserve(AssetIndex asset) noexcept = 0;

        /** @brief Do expensive work on a background task, for the base part and again for each level. */
        [[nodiscard]] virtual Status prepare(const LoadContext& load) noexcept = 0;

        /** @brief Create or extend the object on the main thread. */
        [[nodiscard]] virtual Result<LoadStep> finish(const LoadContext& load) noexcept = 0;

        /** @brief Return the CPU and GPU bytes of the object without its description. */
        [[nodiscard]] virtual u64 get_memory_size(RawHandle handle) const noexcept = 0;

        /** @brief Remove all levels finer than the given one, including one that was only prepared. */
        virtual void trim(RawHandle handle, u32 level) noexcept = 0;

        /** @brief Empty the slot, even if loading stopped after `prepare`. */
        virtual void unload(RawHandle handle) noexcept = 0;

        /** @brief Return an empty slot. */
        virtual void free_slot(RawHandle handle) noexcept = 0;
    };

} // namespace wmoge::asset
