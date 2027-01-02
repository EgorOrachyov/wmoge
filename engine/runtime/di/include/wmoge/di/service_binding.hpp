// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_id.hpp>
#include <wmoge/di/service_traits.hpp>

#include <concepts>
#include <memory>
#include <new>
#include <tuple>
#include <type_traits>
#include <utility>

#if WG_ENABLE_NON_RETAIL
    #include <source_location>
#endif

namespace wmoge::di {

    /** @brief Optional dependency. Passes a pointer that is null when the contract has no binding. */
    template<ServiceContract T>
    struct Maybe;

#if WG_ENABLE_NON_RETAIL
    using ServiceOrigin = std::source_location;
#else
    /** @brief Registration sites are omitted in Shipping. */
    struct ServiceOrigin {
        static constexpr ServiceOrigin current() noexcept { return {}; }
    };
#endif

    namespace detail {

        inline constexpr u32 NO_INDEX = ~u32{0};

        /** @brief Contract identity shared by bindings, dependencies and roots. */
        struct ServiceKey {
            StringId   id;
            StringView name;
        };

        template<ServiceContract T>
        inline constexpr ServiceKey SERVICE_KEY{
            StringId::from_string(ServiceTraits<T>::NAME),
            ServiceTraits<T>::NAME,
        };

        struct Dependency {
            ServiceKey key;
            bool       optional = false;
        };

        /** @brief Type-erased registration. Object pointers address the implementation, never the contract. */
        struct Binding {
            using Construct         = void (*)(void* storage, void* const* dependencies, const void* values) noexcept;
            using Destroy           = void (*)(void* object) noexcept;
            using ToContract        = void* (*)(void* object) noexcept;
            using Initialize        = Status (*)(void* object, const void* descriptor) noexcept;
            using Shutdown          = void (*)(void* object) noexcept;
            using DestroyDescriptor = void (*)(void* descriptor) noexcept;

            ServiceKey    key;
            ServiceOrigin origin;
            bool          replaced = false;

            void*       instance    = nullptr; ///< Borrowed contract pointer. Excludes construction.
            usize       size        = 0;
            usize       alignment   = 0;
            Construct   construct   = nullptr;
            Destroy     destroy     = nullptr;
            ToContract  to_contract = nullptr;
            const void* values      = nullptr;

            u32 first_dependency = 0;
            u32 dependency_count = 0;

            Initialize        initialize         = nullptr;
            Shutdown          shutdown           = nullptr;
            void*             descriptor         = nullptr;
            DestroyDescriptor destroy_descriptor = nullptr;
        };

        template<typename T>
        struct DependencyTraits {
            using Service                     = T;
            using Argument                    = T&;
            static constexpr bool IS_OPTIONAL = false;

            static Argument get(void* contract) noexcept { return *static_cast<T*>(contract); }
        };

        template<ServiceContract T>
        struct DependencyTraits<Maybe<T>> {
            using Service                     = T;
            using Argument                    = T*;
            static constexpr bool IS_OPTIONAL = true;

            static Argument get(void* contract) noexcept { return static_cast<T*>(contract); }
        };

        /** @brief Maps a factory parameter to the dependency that supplies it. */
        template<typename Param>
        struct FactoryParam {
            static_assert(sizeof(Param) == 0, "A factory accepts services as T& and optional services as T*");
        };

        template<typename T>
        struct FactoryParam<T&> {
            using Dependency = std::remove_cv_t<T>;
        };

        template<typename T>
        struct FactoryParam<T*> {
            using Dependency = Maybe<std::remove_cv_t<T>>;
        };

        template<typename T>
        concept ServiceDependency = ServiceContract<typename DependencyTraits<T>::Service>;

        template<typename T>
        concept ServiceValue = std::is_trivially_copyable_v<T> && !std::is_pointer_v<T> && !std::is_member_pointer_v<T>;

        /** @brief Complete type owned by the container and exposed through its public base or itself. */
        template<typename Impl, typename T>
        concept ServiceImplementation =
            std::is_class_v<Impl> && std::same_as<Impl, std::remove_cv_t<Impl>> && !std::is_abstract_v<Impl>
            && std::is_destructible_v<Impl> && std::is_convertible_v<Impl*, T*>;

        template<typename Impl>
        concept HasShutdown = requires(Impl& service) {
            { service.shutdown() } -> std::same_as<void>;
        };

        template<typename Impl>
        concept HasInitialize = requires(Impl& service) {
            { service.initialize() } -> std::same_as<Status>;
        };

        template<typename Impl, typename Desc>
        concept HasDescriptorInitialize = requires(Impl& service, const Desc& desc) {
            { service.initialize(desc) } -> std::same_as<Status>;
        };

        template<typename Impl, typename Values, typename... Deps>
        void construct_service(
            void*                         storage,
            [[maybe_unused]] void* const* dependencies,
            [[maybe_unused]] const void*  values
        ) noexcept {
            [&]<usize... D, usize... V>(std::index_sequence<D...>, std::index_sequence<V...>) {
                std::construct_at(
                    static_cast<Impl*>(storage),
                    DependencyTraits<Deps>::get(dependencies[D])...,
                    std::get<V>(*static_cast<const Values*>(values))...
                );
            }(std::index_sequence_for<Deps...>{}, std::make_index_sequence<std::tuple_size_v<Values>>{});
        }

        /** @brief Initializes storage from the returned prvalue, so immovable services work. */
        template<typename Impl, typename... Params>
        void
        construct_from_factory(void* storage, [[maybe_unused]] void* const* dependencies, const void* values) noexcept {
            using Function      = Impl (*)(Params...);
            const auto function = *static_cast<const Function*>(values);
            [&]<usize... D>(std::index_sequence<D...>) {
                ::new (storage) Impl(
                    function(DependencyTraits<typename FactoryParam<Params>::Dependency>::get(dependencies[D])...)
                );
            }(std::index_sequence_for<Params...>{});
        }

        template<typename Impl>
        void destroy_object(void* object) noexcept {
            std::destroy_at(static_cast<Impl*>(object));
        }

        template<typename T, typename Impl>
        void* convert_to_contract(void* object) noexcept {
            return static_cast<T*>(static_cast<Impl*>(object));
        }

        template<typename Impl>
        Status initialize_service(void* object, const void*) noexcept {
            return static_cast<Impl*>(object)->initialize();
        }

        template<typename Impl, typename Desc>
        Status initialize_service_with(void* object, const void* descriptor) noexcept {
            return static_cast<Impl*>(object)->initialize(*static_cast<const Desc*>(descriptor));
        }

        template<typename Impl>
        void shutdown_service(void* object) noexcept {
            static_cast<Impl*>(object)->shutdown();
        }

    } // namespace detail

} // namespace wmoge::di
