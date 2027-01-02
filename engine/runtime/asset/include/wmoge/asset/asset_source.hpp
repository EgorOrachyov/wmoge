// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/io/file_system.hpp>

namespace wmoge::asset {

    struct Manifest;

    /** @brief Provides cooked assets. Everything it returns must stay valid and unchanged while a system uses it. */
    class AssetSource {
    public:
        virtual ~AssetSource() = default;

        [[nodiscard]] virtual const Manifest& get_manifest() const noexcept = 0;

        /** @brief Return the open file of a package, or null if each load opens it by its path. */
        [[nodiscard]] virtual io::FileHandle get_file(u32 package) const noexcept = 0;

        /** @brief Return the virtual path of a package without an open file. */
        [[nodiscard]] virtual StringView get_path(u32 package) const noexcept = 0;
    };

} // namespace wmoge::asset
