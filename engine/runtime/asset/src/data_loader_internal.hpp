// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_loader.hpp>
#include <wmoge/core/containers/bounded_pool.hpp>

namespace wmoge::asset::detail {

    /** @brief Loader of all assets without a runtime object. Its slots lead to the descriptions. */
    class DataLoader final : public AssetLoader {
    public:
        struct Slot {
            AssetIndex  asset       = AssetIndex::Invalid;
            const void* description = nullptr; ///< Null until the asset is loaded.
        };

        explicit DataLoader(Allocator& allocator) noexcept
            : m_slots(allocator) {}

        [[nodiscard]] Status initialize(usize max_assets) noexcept {
            return m_slots.try_reserve(max_assets, WG_ALLOC_META("asset data slots"));
        }

        [[nodiscard]] const Slot& get(RawHandle handle) const noexcept { return m_slots.get(to_handle<Slot>(handle)); }

        [[nodiscard]] RawHandle reserve(AssetIndex asset) noexcept override {
            return to_raw_handle(m_slots.try_emplace(Slot{.asset = asset}));
        }

        [[nodiscard]] Status prepare(const LoadContext&) noexcept override { return {}; }

        [[nodiscard]] Result<LoadStep> finish(const LoadContext& load) noexcept override {
            m_slots.get(to_handle<Slot>(load.handle)).description = load.description;
            return LoadStep::Done;
        }

        [[nodiscard]] u64 get_memory_size(RawHandle) const noexcept override { return 0; }
        void trim(RawHandle, u32) noexcept override {}
        void unload(RawHandle handle) noexcept override { m_slots.get(to_handle<Slot>(handle)).description = nullptr; }
        void free_slot(RawHandle handle) noexcept override { m_slots.destroy(to_handle<Slot>(handle)); }

    private:
        BoundedPool<Slot> m_slots;
    };

} // namespace wmoge::asset::detail
