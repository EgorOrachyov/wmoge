// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/cooking/package_writer.hpp>

#include <wmoge/asset/package_format.hpp>
#include <wmoge/core/checksum.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/reflection/object_view.hpp>
#include <wmoge/serialization/cooked_file.hpp>
#include <wmoge/serialization_tools/cooking.hpp>

#include <string>

namespace wmoge::cooking {

    namespace {

        /** @brief Return the path of a file in a folder, or an empty text if it is invalid. */
        [[nodiscard]] std::string join(StringView folder, const std::string& name) {
            char                     buffer[io::MAX_PATH_SIZE + 1];
            const Result<StringView> path = io::join_path(folder, name, buffer);
            return path ? std::string(path.value()) : std::string();
        }

        [[nodiscard]] Status write_blocks(
            io::FileSystem&                      files,
            const std::vector<ddc::CookedEntry>& entries,
            const Fingerprint&                   fingerprint,
            const std::string&                   path
        ) {
            Result<io::FileWriter> writer = files.open_writer(path, io::WriterMode::Create);
            WG_TRY(writer.status());
            byte header[asset::PACKAGE_HEADER_SIZE];
            asset::write_package_header({.fingerprint = fingerprint}, header);
            WG_TRY(writer.value().write(header));
            for (const ddc::CookedEntry& entry : entries) {
                WG_TRY(entry.table.visit_blocks(files, entry.path, [&](const ddc::CookedBlock&, Span<const byte> data) {
                    return writer.value().write(data);
                }));
            }

            return writer.value().close();
        }

    } // namespace

    bool write_package(
        io::FileSystem&                     files,
        std::vector<ddc::CookedEntry>&      entries,
        const std::vector<ddc::PublicName>& names,
        StringView                          folder,
        StringView                          name,
        serialization_tools::Diagnostics&   diagnostics
    ) {
        asset::ManifestSource manifest;
        if (!ddc::build_manifest(entries, names, ddc::ManifestLayout::OnePackage, manifest, diagnostics)) {
            return false;
        }

        // The manifest contains all checksums, so its hash identifies the whole build.
        std::vector<byte>             block;
        const std::string             file = std::string(name) + ".wgpak";
        const reflection::ObjectView  view(manifest);
        asset::ManifestPackageSource& package = manifest.packages[0];
        package.file                          = file;
        if (!serialization_tools::cook_object(view, {}, block, diagnostics)) {
            return false;
        }

        package.fingerprint = compute_fingerprint(block);
        if (!serialization_tools::cook_object(view, {}, block, diagnostics)) {
            return false;
        }

        std::vector<byte> manifest_file(serialization::get_cooked_file_size(block));
        const std::string package_path = join(folder, file);
        const std::string temporary    = package_path + ".tmp";
        Status            status       = serialization::write_cooked_file(block, manifest_file);
        if (status) {
            status = write_blocks(files, entries, package.fingerprint, temporary);
            if (status) {
                status = files.rename(temporary, package_path);
            }

            if (!status) {
                static_cast<void>(files.remove_file(temporary));
            }
        }

        if (status) {
            const std::string path = join(folder, std::string(name) + ".wgmanifest");
            status                 = files.write_file(path, manifest_file, io::Durability::Rebuildable);
        }

        if (!status) {
            diagnostics.add(0, {}, fmt::format("cannot write '{}': {}", package_path, status));
        }

        return status.is_ok();
    }

} // namespace wmoge::cooking
