// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset/asset_source.hpp>
#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/core/status.hpp>

namespace wmoge::asset {

    struct ManifestPackage;

    /** @brief Reads packages through their manifest. All files stay open until the source is closed. */
    class PackageSource final : public AssetSource {
    public:
        WG_ENGINE_API explicit PackageSource(io::FileSystem& files, MemoryDomainId memory_domain = 0) noexcept;
        WG_ENGINE_API ~PackageSource() override;

        PackageSource(const PackageSource&)            = delete;
        PackageSource& operator=(const PackageSource&) = delete;

        /**
         * @brief Read a `.wgmanifest` file and open its packages in the same folder. Blocks, so call it at startup.
         * Return VersionMismatch if a package belongs to another build.
         */
        WG_ENGINE_API Status open(StringView path) noexcept;

        /** @brief Close all files. No asset system may use the source. */
        WG_ENGINE_API void close() noexcept;

        [[nodiscard]] WG_ENGINE_API const Manifest& get_manifest() const noexcept override;
        [[nodiscard]] WG_ENGINE_API io::FileHandle get_file(u32 package) const noexcept override;
        [[nodiscard]] WG_ENGINE_API StringView get_path(u32 package) const noexcept override;

    private:
        Status open_impl(StringView path) noexcept;
        Status read_manifest(StringView path) noexcept;
        Status open_package(StringView folder, const ManifestPackage& package) noexcept;

    private:
        io::FileSystem&       m_files;
        SystemAllocator       m_allocator;
        byte*                 m_memory   = nullptr; ///< Whole manifest file.
        const Manifest*       m_manifest = nullptr;
        Array<io::FileHandle> m_packages;
    };

} // namespace wmoge::asset
