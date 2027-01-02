// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/string_view.hpp>

#include <utility>

namespace wmoge::platform {

    /** @brief Owns a loaded shared library and unloads it on destruction. */
    class DynamicLibrary {
    public:
        /** @brief Own no library. */
        DynamicLibrary() noexcept = default;

        /**
         * @brief Load from an absolute path. Other paths yield InvalidArgument and a missing file NotFound.
         * Dependencies resolve only from the folder of the library and system locations.
         */
        [[nodiscard]] WG_ENGINE_API static Result<DynamicLibrary> load(StringView path) noexcept;

        WG_ENGINE_API ~DynamicLibrary();

        DynamicLibrary(DynamicLibrary&& other) noexcept
            : m_native(std::exchange(other.m_native, nullptr)) {}

        DynamicLibrary& operator=(DynamicLibrary&& other) noexcept {
            std::swap(m_native, other.m_native);
            return *this;
        }

        /** @brief Return null if the library does not export the name. */
        [[nodiscard]] WG_ENGINE_API void* find_symbol(const char* name) const noexcept;

        /** @brief Give up ownership and leave the library loaded until the process exits. */
        void keep_loaded() noexcept { m_native = nullptr; }

    private:
        explicit DynamicLibrary(void* native) noexcept
            : m_native(native) {}

    private:
        void* m_native = nullptr;
    };

} // namespace wmoge::platform
