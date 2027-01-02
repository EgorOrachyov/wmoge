// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>

namespace wmoge::io {
    class FileSystem;
} // namespace wmoge::io

namespace wmoge::rhi {
    class Device;
} // namespace wmoge::rhi

namespace wmoge::render {

    /**
     * @brief File with the pipelines that the driver has compiled, so that the next start creates them faster.
     *
     * Load it before the device exists and give `get_data` to `rhi::DeviceDesc::pipeline_cache`. No failure is serious,
     * because the driver can always compile again.
     */
    class DriverCache {
    public:
        WG_ENGINE_API explicit DriverCache(Allocator& allocator) noexcept;

        DriverCache(const DriverCache&)            = delete;
        DriverCache& operator=(const DriverCache&) = delete;

        /** @brief Read the file. Afterwards, the cache is empty if the file is missing or damaged. */
        WG_ENGINE_API void load(io::FileSystem& files, StringView path) noexcept;

        [[nodiscard]] WG_ENGINE_API Span<const byte> get_data() const noexcept;

        /**
         * @brief Return whether the file contains all pipelines of this game for this GPU and driver.
         * @param game Result of `get_pipeline_key`.
         */
        [[nodiscard]] WG_ENGINE_API bool is_complete(const rhi::Device& device, const Fingerprint& game) const noexcept;

        /**
         * @brief Write everything that the driver has compiled, unless the loaded file already contains it.
         * @param game Given after a finished PipelineWarmup, null if pipelines may be missing.
         */
        WG_ENGINE_API Status
        save(io::FileSystem& files, StringView path, rhi::Device& device, const Fingerprint* game = nullptr) noexcept;

    private:
        Status read(io::FileSystem& files, StringView path) noexcept;

    private:
        Allocator&  m_allocator;
        Array<byte> m_file; ///< Header and data.
    };

} // namespace wmoge::render
