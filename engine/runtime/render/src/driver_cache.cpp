// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "log_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/io/file_system.hpp>
#include <wmoge/render/driver_cache.hpp>
#include <wmoge/rhi/device.hpp>

#include <cstring>

namespace wmoge::render {

    namespace {

        constexpr u64 MAGIC         = 0x3130'4344'4D47'5700; ///< Includes the version of the format.
        constexpr u64 MAX_FILE_SIZE = u64{256} << 20;        ///< Old pipelines stay in the cache, so begin anew.

        struct Header {
            u64         magic    = MAGIC;
            u64         size     = 0; ///< Bytes of the data.
            u64         checksum = 0; ///< Of the data. Some drivers crash if it is damaged.
            Fingerprint key{};        ///< Of a complete cache, otherwise zero.

            bool operator==(const Header&) const noexcept = default;
        };

        [[nodiscard]] Header read_header(Span<const byte> file) noexcept {
            Header header;
            std::memcpy(&header, file.data(), sizeof(header));
            return header;
        }

        [[nodiscard]] Fingerprint make_key(const rhi::Device& device, const Fingerprint& game) noexcept {
            const Fingerprint parts[] = {game, device.get_caps().driver_key};
            return compute_fingerprint(std::as_bytes(Span<const Fingerprint>(parts)));
        }

    } // namespace

    DriverCache::DriverCache(Allocator& allocator) noexcept
        : m_allocator(allocator),
          m_file(allocator) {}

    void DriverCache::load(io::FileSystem& files, StringView path) noexcept {
        WG_PROFILE_SCOPE("DriverCache::load");
        const Status status = read(files, path);
        if (!status) {
            m_file.clear();
            if (status.get_code() != StatusCode::NotFound) {
                WG_LOG_WARNING(LOG_RENDER, "The driver cache '{}' starts empty: {}", path, status);
            }
        }
    }

    Status DriverCache::read(io::FileSystem& files, StringView path) noexcept {
        m_file.clear();
        const auto file = files.open(path);
        WG_TRY(file.status());
        const u64 size   = files.get_size(file.value());
        Status    status = size >= sizeof(Header) && size <= MAX_FILE_SIZE ? StatusCode::Ok : StatusCode::CorruptData;
        if (status) {
            status = m_file.try_reserve(static_cast<usize>(size), WG_ALLOC_META("driver cache"));
        }

        if (status) {
            m_file.resize(static_cast<usize>(size));
            status = files.read(file.value(), 0, m_file.as_span());
        }

        files.close(file.value());
        WG_TRY(status);
        const Header header = read_header(m_file.as_span());
        const bool   is_ok  = header.magic == MAGIC && header.size == size - sizeof(Header)
                              && header.checksum == compute_checksum(m_file.as_span().subspan(sizeof(Header)));
        return is_ok ? StatusCode::Ok : StatusCode::CorruptData;
    }

    Span<const byte> DriverCache::get_data() const noexcept {
        return m_file.empty() ? Span<const byte>() : m_file.as_span().subspan(sizeof(Header));
    }

    bool DriverCache::is_complete(const rhi::Device& device, const Fingerprint& game) const noexcept {
        return !m_file.empty() && read_header(m_file.as_span()).key == make_key(device, game);
    }

    Status
    DriverCache::save(io::FileSystem& files, StringView path, rhi::Device& device, const Fingerprint* game) noexcept {
        WG_PROFILE_SCOPE("DriverCache::save");

        // Background jobs may create more pipelines between the two calls.
        constexpr u32 MAX_TRIES = 4;
        Array<byte>   file(m_allocator);
        Status        status = StatusCode::OutOfCapacity;
        for (u32 i = 0; i < MAX_TRIES && status.get_code() == StatusCode::OutOfCapacity; ++i) {
            const auto wanted = device.read_pipeline_cache({});
            WG_TRY(wanted.status());
            if (wanted.value() == 0) {
                return StatusCode::Ok;
            }

            file.clear();
            WG_TRY(file.try_reserve(sizeof(Header) + wanted.value(), WG_ALLOC_META("driver cache")));
            file.resize(sizeof(Header) + wanted.value());
            const auto size = device.read_pipeline_cache(file.as_span().subspan(sizeof(Header)));
            status          = size.status();
            if (status) {
                file.resize(sizeof(Header) + size.value());
            }
        }

        WG_TRY(status);
        const Span<const byte> data = file.as_span().subspan(sizeof(Header));
        Header                 header{.size = data.size(), .checksum = compute_checksum(data)};
        if (game != nullptr) {
            header.key = make_key(device, *game);
        }

        if (!m_file.empty() && read_header(m_file.as_span()) == header) {
            return StatusCode::Ok;
        }

        std::memcpy(file.data(), &header, sizeof(header));
        return files.write_file(path, file.as_span(), io::Durability::Rebuildable);
    }

} // namespace wmoge::render
