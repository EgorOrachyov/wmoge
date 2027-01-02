// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset_tools/asset_file.hpp>

#include <wmoge/core/format.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/path.hpp>

#include <random>

namespace wmoge::asset_tools {

    Status read_file(io::FileSystem& files, StringView path, std::vector<byte>& out_data) {
        const Result<io::FileHandle> file = files.open(path);
        WG_TRY(file.status());
        out_data.resize(static_cast<usize>(files.get_size(file.value())));
        const Status status = files.read(file.value(), 0, out_data);
        files.close(file.value());
        return status;
    }

    std::string resolve_path(StringView file_in_root, StringView location) {
        return std::string(file_in_root.substr(0, file_in_root.find(":/") + 2)) + std::string(location);
    }

    asset::AssetId generate_asset_id() {
        std::random_device device;
        Uuid               id;
        for (usize i = 0; i < sizeof(id.bytes); i += sizeof(u32)) {
            const u32 value = device();
            for (usize k = 0; k < sizeof(u32); ++k) {
                id.bytes[i + k] = static_cast<u8>(value >> (8 * k));
            }
        }

        // Version 4 of RFC 9562.
        id.bytes[6] = static_cast<u8>((id.bytes[6] & 0x0F) | 0x40);
        id.bytes[8] = static_cast<u8>((id.bytes[8] & 0x3F) | 0x80);
        return asset::AssetId(id);
    }

    bool AssetFile::read(
        io::FileSystem&                   files,
        const AssetTypeRegistry&          types,
        StringView                        path,
        serialization_tools::Diagnostics& diagnostics
    ) {
        m_path           = std::string(path);
        m_type           = nullptr;
        diagnostics.file = m_path;
        std::vector<byte> data;
        if (const Status status = read_file(files, path, data); !status) {
            diagnostics.add(0, {}, fmt::format("cannot read the file: {}", status));
            return false;
        }

        const std::string text(reinterpret_cast<const char*>(data.data()), data.size());
        if (!m_document.parse(m_path, text, diagnostics)) {
            return false;
        }

        if (!m_document.id()) {
            diagnostics.add(0, "id", "an asset needs an ID");
            return false;
        }

        m_type = types.find_extension(io::get_extension(path));
        if (!m_type) {
            diagnostics.add(0, "type", "no asset type uses this extension");
        } else if (m_type->description->name != m_document.type()) {
            diagnostics.add(
                0,
                "type",
                "this extension belongs to " + std::string(m_type->description->name) + ", not to " + m_document.type()
            );
        }

        return diagnostics.empty();
    }

} // namespace wmoge::asset_tools
