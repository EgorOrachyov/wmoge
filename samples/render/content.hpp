// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/status.hpp>

#include <memory>

namespace wmoge {
    namespace asset {
        class AssetSource;
    } // namespace asset

    namespace io {
        class FileSystem;
    } // namespace io
} // namespace wmoge

namespace wmoge::sample {

    /** @brief Cook the project under the root `project` and open the results from the cache. */
    [[nodiscard]] Status cook_content(io::FileSystem& files, std::unique_ptr<asset::AssetSource>& out_source);

} // namespace wmoge::sample
