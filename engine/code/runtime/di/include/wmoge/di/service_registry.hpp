// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/containers/array.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/memory/linear_allocator.hpp>
#include <wmoge/core/optional.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/di/service_binding.hpp>

namespace wmoge::di {

    class ServiceContainer;
    class ServiceLifecycle;
    class ServiceRegistry;

    /** @brief Fixed registration capacity. Exceeding it is reported by ServiceContainer::construct. */
    struct ServiceRegistryDesc {
        u32   max_bindings     = 256;       ///< Bound contracts, also the limit for distinct roots.
        u32   max_dependencies = 1024;      ///< Dependency edges, including those of replaced bindings.
        usize value_bytes      = 64 * 1024; ///< Constructor values, factories and lifecycle descriptors.
    };

    namespace detail {

        class ServiceGraph;

        enum class RegistrationErrorKind : u8 {
            DuplicateBinding,
            NameCollision,
            MissingReplacementTarget,
            RepeatedReplacement,
            BindingCapacity,
            DependencyCapacity,
            RootCapacity,
            ValueCapacity,
        };

        struct RegistrationError {
            RegistrationErrorKind kind;
            StringView            name;
            StringView            other; ///< Name of the conflicting contract, if any.
            ServiceOrigin         origin;
            ServiceOrigin         other_origin;
        };

        struct Root {
            ServiceKey    key;
            ServiceOrigin origin;
        };

        /** @brief Final fluent step. A null binding belongs to a call that already recorded an error. */
        template<typename Impl>
        class LifecycleBuilder {
        public:
            LifecycleBuilder(ServiceRegistry& registry, Binding* binding) noexcept
                : m_registry(registry),
                  m_binding(binding) {}

            /** @brief Run Impl::initialize() and Impl::shutdown() through ServiceLifecycle. */
            void lifecycle();

            /** @brief Copy the descriptor and pass it to Impl::initialize(const Desc&). */
            template<typename Desc>
            void lifecycle(const Desc& desc);

        protected:
            ServiceRegistry& m_registry;
            Binding*         m_binding;
        };

        /** @brief Names constructor arguments of an implementation without a default constructor. */
        template<typename Impl>
        class [[nodiscard("The implementation needs with<...>() to be constructed")]] ConstructorBuilder {
        public:
            ConstructorBuilder(ServiceRegistry& registry, Binding* binding) noexcept
                : m_registry(registry),
                  m_binding(binding) {}

            /** @brief List constructor dependencies in order, followed by trivially copyable identity values. */
            template<ServiceDependency... Deps, typename... Values>
            LifecycleBuilder<Impl> with(const Values&... values);

        private:
            ServiceRegistry& m_registry;
            Binding*         m_binding;
        };

        /** @brief Default construction, unless constructor arguments follow. */
        template<typename Impl>
        class DefaultBuilder : public LifecycleBuilder<Impl> {
        public:
            using LifecycleBuilder<Impl>::LifecycleBuilder;

            template<ServiceDependency... Deps, typename... Values>
            LifecycleBuilder<Impl> with(const Values&... values);
        };

        template<typename Impl>
        using ImplementationBuilder =
            std::conditional_t<std::is_default_constructible_v<Impl>, DefaultBuilder<Impl>, ConstructorBuilder<Impl>>;

        /** @brief Selects how a contract is provided. */
        template<ServiceContract T>
        class [[nodiscard("The binding needs an implementation, factory or instance")]] BindingBuilder {
        public:
            BindingBuilder(ServiceRegistry& registry, Binding* binding) noexcept
                : m_registry(registry),
                  m_binding(binding) {}

            /** @brief Construct Impl, which is T or derives publicly from it. */
            template<ServiceImplementation<T> Impl>
            ImplementationBuilder<Impl> to();

            auto to_self()
                requires ServiceImplementation<T, T>
            {
                return to<T>();
            }

            /** @brief Construct the value returned by a captureless `Impl function(Deps...)` in place. */
            template<typename Function>
            auto to_factory(Function function);

            /** @brief Borrow an object that outlives the container. */
            void to_instance(T& object) noexcept;

        private:
            template<typename Impl>
            void set_implementation() noexcept;

            template<typename Impl, typename... Params>
            LifecycleBuilder<Impl> bind_factory(Impl (*function)(Params...));

            ServiceRegistry& m_registry;
            Binding*         m_binding;
        };

    } // namespace detail

    /**
     * @brief Temporary service registrations, used by one thread during startup.
     * The allocator outlives the registry. Keep the registry alive until ServiceLifecycle::initialize returns.
     */
    class ServiceRegistry {
    public:
        explicit ServiceRegistry(Allocator& allocator) noexcept
            : m_allocator(allocator),
              m_bindings(allocator),
              m_dependencies(allocator),
              m_roots(allocator),
              m_errors(allocator) {}

        ~ServiceRegistry() { release(); }

        ServiceRegistry(const ServiceRegistry&)            = delete;
        ServiceRegistry& operator=(const ServiceRegistry&) = delete;

        /** @brief Reserve all registration storage. */
        WG_ENGINE_API Status initialize(ServiceRegistryDesc desc) noexcept;

        /** @brief Free all registrations and startup values. */
        WG_ENGINE_API void release() noexcept;

        /** @brief Register the provider of a contract. A second binding is an error. */
        template<ServiceContract T>
        detail::BindingBuilder<T> bind(ServiceOrigin origin = ServiceOrigin::current()) {
            return {*this, add_binding(detail::SERVICE_KEY<T>, origin)};
        }

        /** @brief Substitute an existing binding once. Reserved for application profiles. */
        template<ServiceContract T>
        detail::BindingBuilder<T> replace(ServiceOrigin origin = ServiceOrigin::current()) {
            return {*this, replace_binding(detail::SERVICE_KEY<T>, origin)};
        }

        /** @brief Declare a root, which makes the contract accessible through ServiceContainer::get. */
        template<ServiceContract T>
        void require(ServiceOrigin origin = ServiceOrigin::current()) {
            add_root(detail::SERVICE_KEY<T>, origin);
        }

    private:
        friend class ServiceContainer;
        friend class ServiceLifecycle;
        friend class detail::ServiceGraph;

        template<typename>
        friend class detail::LifecycleBuilder;

        template<typename>
        friend class detail::ConstructorBuilder;

        template<ServiceContract>
        friend class detail::BindingBuilder;

        WG_ENGINE_API detail::Binding* add_binding(const detail::ServiceKey& key, ServiceOrigin origin) noexcept;
        WG_ENGINE_API detail::Binding* replace_binding(const detail::ServiceKey& key, ServiceOrigin origin) noexcept;
        WG_ENGINE_API void add_root(const detail::ServiceKey& key, ServiceOrigin origin) noexcept;
        WG_ENGINE_API void
        set_dependencies(detail::Binding& binding, Span<const detail::Dependency> dependencies) noexcept;
        WG_ENGINE_API void* allocate_value(const detail::Binding& binding, usize size, usize alignment) noexcept;

        template<typename Impl, detail::ServiceDependency... Deps, typename... Values>
        void set_constructor(detail::Binding& binding, const Values&... values);

        template<typename T, typename... Args>
        T* store_value(const detail::Binding& binding, const Args&... args);

        u32 find_binding(StringId id) const noexcept;
        void verify_open() const noexcept;
        void seal() noexcept { m_sealed = true; }
        void add_error(const detail::RegistrationError& error) noexcept;

    private:
        Allocator&                       m_allocator;
        Array<detail::Binding>           m_bindings;
        Array<detail::Dependency>        m_dependencies;
        Array<detail::Root>              m_roots;
        Array<detail::RegistrationError> m_errors;
        void*                            m_value_storage = nullptr;
        Optional<LinearAllocator>        m_values;
        usize                            m_dropped_errors = 0;
        bool                             m_over_capacity  = false;
        bool                             m_sealed         = false;
    };

} // namespace wmoge::di

#include <wmoge/di/service_registry.inl>
