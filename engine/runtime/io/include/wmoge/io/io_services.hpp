// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace io {
        class AsyncIo;
        class FileSystem;
        struct AsyncIoDesc;
        struct FileSystemDesc;
    } // namespace io

    template<>
    struct di::ServiceTraits<io::FileSystem> {
        static constexpr StringView NAME = "io.file_system";
    };

    template<>
    struct di::ServiceTraits<io::AsyncIo> {
        static constexpr StringView NAME = "io.async_io";
    };

} // namespace wmoge

namespace wmoge::io {

    /** @brief Let the container create the file system. */
    WG_ENGINE_API void register_services(
        di::ServiceRegistry&  registry,
        const FileSystemDesc& file_system_desc,
        const AsyncIoDesc&    async_io_desc
    );

    /** @brief Borrow a file system that was initialized during bootstrap and outlives the container. */
    WG_ENGINE_API void
    register_services(di::ServiceRegistry& registry, FileSystem& file_system, const AsyncIoDesc& async_io_desc);

} // namespace wmoge::io
