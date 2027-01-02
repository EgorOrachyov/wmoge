// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/platform/dynamic_library.hpp>

#include "log_internal.hpp"

#include <wmoge/core/fixed_string.hpp>

#include <dlfcn.h>
#include <unistd.h>

namespace wmoge::platform {

    Result<DynamicLibrary> DynamicLibrary::load(StringView path) noexcept {
        if (!path.starts_with('/') || path.find('\0') != StringView::npos) {
            return StatusCode::InvalidArgument;
        }

        FixedString<1024> native_path;
        if (!native_path.try_assign(path)) {
            return StatusCode::OutOfCapacity;
        }

        void* library = dlopen(native_path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (library == nullptr) {
            const char* error = dlerror();
            WG_LOG_ERROR(
                LOG_PLATFORM,
                "Loading library '{}' failed: {}",
                path,
                StringView{error != nullptr ? error : "unknown error"}
            );
            return access(native_path.c_str(), F_OK) != 0 ? StatusCode::NotFound : StatusCode::SystemError;
        }

        return DynamicLibrary{library};
    }

    DynamicLibrary::~DynamicLibrary() {
        if (m_native != nullptr) {
            dlclose(m_native);
        }
    }

    void* DynamicLibrary::find_symbol(const char* name) const noexcept {
        return m_native != nullptr ? dlsym(m_native, name) : nullptr;
    }

} // namespace wmoge::platform
