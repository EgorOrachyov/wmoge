// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/package_source.hpp>

#include "log_internal.hpp"

#include <wmoge/asset/manifest.generated.hpp>
#include <wmoge/asset/package_format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/schema/schema.hpp>
#include <wmoge/serialization/cooked_file.hpp>

namespace wmoge::asset {

    PackageSource::PackageSource(io::FileSystem& files, MemoryDomainId memory_domain) noexcept
        : m_files(files),
          m_allocator(memory_domain),
          m_packages(m_allocator) {}

    PackageSource::~PackageSource() {
        close();
    }

    Status PackageSource::open(StringView path) noexcept {
        WG_VERIFY(!m_memory, "The source is already open");
        const Status status = open_impl(path);
        if (!status) {
            WG_LOG_ERROR(LOG_ASSET, "Cannot open the packages of '{}': {}", path, status);
            close();
        }

        return status;
    }

    void PackageSource::close() noexcept {
        for (const io::FileHandle file : m_packages) {
            m_files.close(file);
        }

        m_packages.release();
        m_allocator.deallocate(m_memory);
        m_memory   = nullptr;
        m_manifest = nullptr;
    }

    const Manifest& PackageSource::get_manifest() const noexcept {
        WG_VERIFY(m_manifest);
        return *m_manifest;
    }

    io::FileHandle PackageSource::get_file(u32 package) const noexcept {
        return m_packages[package];
    }

    StringView PackageSource::get_path(u32) const noexcept {
        return {};
    }

    Status PackageSource::open_impl(StringView path) noexcept {
        WG_TRY(read_manifest(path));
        const Span<const ManifestPackage> packages = m_manifest->packages.view();
        if (packages.empty()) {
            return {};
        }

        WG_TRY(m_packages.try_reserve(packages.size(), WG_ALLOC_META("asset packages")));
        for (const ManifestPackage& package : packages) {
            WG_TRY(open_package(io::get_parent_path(path), package));
        }

        return {};
    }

    Status PackageSource::read_manifest(StringView path) noexcept {
        const Result<io::FileHandle> file = m_files.open(path);
        WG_TRY(file.status());
        const u64 size   = m_files.get_size(file.value());
        Status    status = size ? StatusCode::OutOfMemory : StatusCode::CorruptData;
        if (size) {
            m_memory = static_cast<byte*>(m_allocator.try_allocate(
                static_cast<usize>(size),
                serialization::COOKED_FILE_ALIGNMENT,
                WG_ALLOC_META("asset manifest")
            ));
        }

        const Span<byte> memory(m_memory, m_memory ? static_cast<usize>(size) : 0);
        if (m_memory) {
            status = m_files.read(file.value(), 0, memory);
        }

        m_files.close(file.value());
        WG_TRY(status);
        const Result<Span<byte>> block = serialization::open_cooked_file(memory);
        WG_TRY(block.status());
        const Result<const Manifest*> manifest = schema::open_block<Manifest>(block.value());
        WG_TRY(manifest.status());
        m_manifest = manifest.value();
        return {};
    }

    Status PackageSource::open_package(StringView folder, const ManifestPackage& package) noexcept {
        char                     buffer[io::MAX_PATH_SIZE + 1];
        const Span<const char>   name = package.file.view();
        const Result<StringView> path = io::join_path(folder, StringView(name.data(), name.size()), buffer);
        WG_TRY(path.status());
        const Result<io::FileHandle> file = m_files.open(path.value());
        WG_TRY(file.status());
        m_packages.push_back(file.value());
        if (m_files.get_size(file.value()) != package.size || package.size < PACKAGE_HEADER_SIZE) {
            WG_LOG_ERROR(LOG_ASSET, "Package '{}' does not have the size that its manifest states", path.value());
            return StatusCode::VersionMismatch;
        }

        byte          bytes[PACKAGE_HEADER_SIZE];
        PackageHeader header;
        WG_TRY(m_files.read(file.value(), 0, bytes));
        WG_TRY(read_package_header(bytes, header));
        if (header.fingerprint != package.fingerprint) {
            WG_LOG_ERROR(LOG_ASSET, "Package '{}' belongs to another build than its manifest", path.value());
            return StatusCode::VersionMismatch;
        }

        return {};
    }

} // namespace wmoge::asset
