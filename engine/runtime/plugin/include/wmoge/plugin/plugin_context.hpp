// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/fixed_array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge::di {
    class ServiceRegistry;
} // namespace wmoge::di

namespace wmoge::plugin {

    /**
     * @brief What a plugin can use during registration.
     *
     * The application lends objects that must exist before DI, which are the type registry and the settings. Plugins
     * must not keep the context.
     */
    class PluginContext {
    public:
        explicit PluginContext(di::ServiceRegistry& services) noexcept
            : m_services(services) {}

        PluginContext(const PluginContext&)            = delete;
        PluginContext& operator=(const PluginContext&) = delete;

        [[nodiscard]] di::ServiceRegistry& services() const noexcept { return m_services; }

        /** @brief Return an object offered by the application, or null. */
        template<di::ServiceContract T>
        [[nodiscard]] T* find() const noexcept {
            return static_cast<T*>(find(ID<T>));
        }

        /** @brief Lend one object of a type for the duration of registration. */
        template<di::ServiceContract T>
        void offer(T& object) noexcept {
            offer(ID<T>, &object);
        }

    private:
        static constexpr usize MAX_OFFERS = 8;

        template<di::ServiceContract T>
        static constexpr StringId ID = StringId::from_string(di::ServiceTraits<T>::NAME);

        struct Offer {
            StringId id;
            void*    object;
        };

        [[nodiscard]] WG_ENGINE_API void* find(StringId id) const noexcept;
        WG_ENGINE_API void offer(StringId id, void* object) noexcept;

    private:
        di::ServiceRegistry&          m_services;
        FixedArray<Offer, MAX_OFFERS> m_offers;
    };

} // namespace wmoge::plugin
