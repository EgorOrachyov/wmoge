// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/asset/package_format.hpp>

#include <wmoge/core/assert.hpp>
#include <wmoge/serialization/byte_reader.hpp>
#include <wmoge/serialization/byte_writer.hpp>

#include <cstring>

namespace wmoge::asset {

    namespace {

        constexpr u32 PACKAGE_MAGIC   = 0x4B504757; ///< `WGPK` as text.
        constexpr u32 PACKAGE_VERSION = 1;

    } // namespace

    void write_package_header(const PackageHeader& header, Span<byte, PACKAGE_HEADER_SIZE> out) noexcept {
        serialization::ByteWriter writer(out);
        writer.write_u32(PACKAGE_MAGIC);
        writer.write_u32(PACKAGE_VERSION);
        writer.write_bytes(std::as_bytes(Span<const u8>(header.fingerprint)));
        writer.write_u64(0);
        WG_VERIFY(writer.status());
    }

    Status read_package_header(Span<const byte, PACKAGE_HEADER_SIZE> bytes, PackageHeader& out_header) noexcept {
        serialization::ByteReader reader(bytes);
        if (reader.read_u32() != PACKAGE_MAGIC) {
            return StatusCode::CorruptData;
        }

        if (reader.read_u32() != PACKAGE_VERSION) {
            return StatusCode::VersionMismatch;
        }

        const Span<const byte> fingerprint = reader.read_bytes(out_header.fingerprint.size());
        std::memcpy(out_header.fingerprint.data(), fingerprint.data(), fingerprint.size());
        return {};
    }

} // namespace wmoge::asset
