// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_source.hpp>
#include <wmoge/ddc/manifest_builder.hpp>
#include <wmoge/serialization_tools/block_file.hpp>

#include <vector>

namespace wmoge::ddc {

    /** @brief Lets the runtime read cooked assets directly from the cache. */
    class CacheSource final : public asset::AssetSource {
    public:
        /** @brief Describe the entries in a manifest. Return false after reporting all problems. */
        [[nodiscard]] bool open(
            std::vector<CookedEntry>&         entries,
            const std::vector<PublicName>&    names,
            serialization_tools::Diagnostics& diagnostics
        );

        [[nodiscard]] const asset::Manifest& get_manifest() const noexcept override;
        [[nodiscard]] io::FileHandle get_file(u32 package) const noexcept override;
        [[nodiscard]] StringView get_path(u32 package) const noexcept override;

    private:
        serialization_tools::BlockFile m_file;
        const asset::Manifest*         m_manifest = nullptr;
    };

} // namespace wmoge::ddc
