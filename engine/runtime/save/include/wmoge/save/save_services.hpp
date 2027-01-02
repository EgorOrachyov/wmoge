// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge {

    namespace di {
        class ServiceRegistry;
    } // namespace di

    namespace save {
        class SaveSystem;
        struct SaveSystemDesc;
    } // namespace save

    template<>
    struct di::ServiceTraits<save::SaveSystem> {
        static constexpr StringView NAME = "save.save_system";
    };

} // namespace wmoge

namespace wmoge::save {

    /**
     * @brief Register the save system. Requires the services of `io`, `jobs` and `config` and jobs::JobRegistry. The
     * program also adds the settings with `schema::register_save`. The texts must stay valid until initialization.
     */
    WG_ENGINE_API void register_services(di::ServiceRegistry& registry, const SaveSystemDesc& desc);

} // namespace wmoge::save
