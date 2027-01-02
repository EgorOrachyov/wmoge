// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/io/io_services.hpp>

#include <wmoge/di/service_registry.hpp>
#include <wmoge/io/async_io.hpp>
#include <wmoge/io/file_system.hpp>

namespace wmoge::io {

    void register_services(
        di::ServiceRegistry&  registry,
        const FileSystemDesc& file_system_desc,
        const AsyncIoDesc&    async_io_desc
    ) {
        registry.bind<FileSystem>().to_self().with(file_system_desc.memory_domain).lifecycle(file_system_desc);
        registry.bind<AsyncIo>().to_self().with<FileSystem>(async_io_desc.memory_domain).lifecycle(async_io_desc);
    }

    void register_services(di::ServiceRegistry& registry, FileSystem& file_system, const AsyncIoDesc& async_io_desc) {
        registry.bind<FileSystem>().to_instance(file_system);
        registry.bind<AsyncIo>().to_self().with<FileSystem>(async_io_desc.memory_domain).lifecycle(async_io_desc);
    }

} // namespace wmoge::io
