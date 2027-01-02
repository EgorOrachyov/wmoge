// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/ddc/cache_source.hpp>

#include <wmoge/asset/manifest.generated.hpp>
#include <wmoge/core/assert.hpp>
#include <wmoge/core/format.hpp>

namespace wmoge::ddc {

    bool CacheSource::open(
        std::vector<CookedEntry>&         entries,
        const std::vector<PublicName>&    names,
        serialization_tools::Diagnostics& diagnostics
    ) {
        m_manifest = nullptr;
        asset::ManifestSource manifest;
        if (!build_manifest(entries, names, ManifestLayout::LooseFiles, manifest, diagnostics)) {
            return false;
        }

        std::vector<byte> file;
        Status            status = serialization_tools::build_block_file(reflection::ObjectView(manifest), file);
        if (status) {
            const auto result = m_file.open<asset::Manifest>(file);
            status            = result.status();
            m_manifest        = result ? result.value() : nullptr;
        }

        if (!status) {
            diagnostics.add(0, {}, fmt::format("cannot build the manifest: {}", status));
        }

        return status.is_ok();
    }

    const asset::Manifest& CacheSource::get_manifest() const noexcept {
        WG_VERIFY(m_manifest);
        return *m_manifest;
    }

    io::FileHandle CacheSource::get_file(u32) const noexcept {
        return {};
    }

    StringView CacheSource::get_path(u32 package) const noexcept {
        const Span<const char> path = get_manifest().packages.view()[package].file.view();
        return {path.data(), path.size()};
    }

} // namespace wmoge::ddc
