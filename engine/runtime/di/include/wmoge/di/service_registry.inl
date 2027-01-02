// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

namespace wmoge::di {

    template<typename T, typename... Args>
    T* ServiceRegistry::store_value(const detail::Binding& binding, const Args&... args) {
        void* storage = allocate_value(binding, sizeof(T), alignof(T));
        return storage ? std::construct_at(static_cast<T*>(storage), args...) : nullptr;
    }

    template<typename Impl, detail::ServiceDependency... Deps, typename... Values>
    void ServiceRegistry::set_constructor(detail::Binding& binding, const Values&... values) {
        using Stored = std::tuple<Values...>;
        if constexpr (sizeof...(Values) != 0) {
            binding.values = store_value<Stored>(binding, values...);
        }

        if constexpr (sizeof...(Deps) != 0) {
            const detail::Dependency dependencies[] = {
                {detail::SERVICE_KEY<typename detail::DependencyTraits<Deps>::Service>,
                 detail::DependencyTraits<Deps>::IS_OPTIONAL}...
            };
            set_dependencies(binding, dependencies);
        }

        binding.construct = &detail::construct_service<Impl, Stored, Deps...>;
    }

    namespace detail {

        template<typename Impl>
        void LifecycleBuilder<Impl>::lifecycle() {
            static_assert(HasInitialize<Impl>, "lifecycle() requires Status initialize()");
            static_assert(HasShutdown<Impl>, "lifecycle() requires void shutdown()");
            if (m_binding) {
                m_binding->initialize = &initialize_service<Impl>;
                m_binding->shutdown   = &shutdown_service<Impl>;
            }
        }

        template<typename Impl>
        template<typename Desc>
        void LifecycleBuilder<Impl>::lifecycle(const Desc& desc) {
            static_assert(
                HasDescriptorInitialize<Impl, Desc>,
                "lifecycle(desc) requires Status initialize(const Desc&)"
            );
            static_assert(HasShutdown<Impl>, "lifecycle(desc) requires void shutdown()");
            static_assert(std::is_copy_constructible_v<Desc>, "The registry copies the lifecycle descriptor");
            if (m_binding) {
                m_binding->descriptor         = m_registry.template store_value<Desc>(*m_binding, desc);
                m_binding->destroy_descriptor = &destroy_object<Desc>;
                m_binding->initialize         = &initialize_service_with<Impl, Desc>;
                m_binding->shutdown           = &shutdown_service<Impl>;
            }
        }

        template<typename Impl>
        template<ServiceDependency... Deps, typename... Values>
        LifecycleBuilder<Impl> ConstructorBuilder<Impl>::with(const Values&... values) {
            static_assert(
                (ServiceValue<Values> && ...),
                "Constructor values must be trivially copyable identity. Pass settings through lifecycle(desc)"
            );
            static_assert(
                std::is_constructible_v<Impl, typename DependencyTraits<Deps>::Argument..., const Values&...>,
                "The implementation has no constructor for these dependencies and values"
            );
            if (m_binding) {
                m_registry.template set_constructor<Impl, Deps...>(*m_binding, values...);
            }
            return {m_registry, m_binding};
        }

        template<typename Impl>
        template<ServiceDependency... Deps, typename... Values>
        LifecycleBuilder<Impl> DefaultBuilder<Impl>::with(const Values&... values) {
            return ConstructorBuilder<Impl>(this->m_registry, this->m_binding).template with<Deps...>(values...);
        }

        template<ServiceContract T>
        template<typename Impl>
        void BindingBuilder<T>::set_implementation() noexcept {
            m_binding->size        = sizeof(Impl);
            m_binding->alignment   = alignof(Impl);
            m_binding->destroy     = &destroy_object<Impl>;
            m_binding->to_contract = &convert_to_contract<T, Impl>;
        }

        template<ServiceContract T>
        template<ServiceImplementation<T> Impl>
        ImplementationBuilder<Impl> BindingBuilder<T>::to() {
            if (m_binding) {
                set_implementation<Impl>();
                if constexpr (std::is_default_constructible_v<Impl>) {
                    m_registry.template set_constructor<Impl>(*m_binding);
                }
            }
            return {m_registry, m_binding};
        }

        template<ServiceContract T>
        template<typename Function>
        auto BindingBuilder<T>::to_factory(Function function) {
            static_assert(requires { +function; }, "A factory is a function or a captureless lambda without overloads");
            return bind_factory(+function);
        }

        template<ServiceContract T>
        template<typename Impl, typename... Params>
        LifecycleBuilder<Impl> BindingBuilder<T>::bind_factory(Impl (*function)(Params...)) {
            static_assert(
                ServiceImplementation<Impl, T>,
                "The factory must return the contract or a type derived from it"
            );
            if (m_binding) {
                set_implementation<Impl>();
                m_binding->values = m_registry.template store_value<Impl (*)(Params...)>(*m_binding, function);
                if constexpr (sizeof...(Params) != 0) {
                    const Dependency dependencies[] = {
                        {SERVICE_KEY<typename DependencyTraits<typename FactoryParam<Params>::Dependency>::Service>,
                         DependencyTraits<typename FactoryParam<Params>::Dependency>::IS_OPTIONAL}...
                    };
                    m_registry.set_dependencies(*m_binding, dependencies);
                }
                m_binding->construct = &construct_from_factory<Impl, Params...>;
            }
            return {m_registry, m_binding};
        }

        template<ServiceContract T>
        void BindingBuilder<T>::to_instance(T& object) noexcept {
            if (m_binding) {
                m_binding->instance = std::addressof(object);
            }
        }

    } // namespace detail

} // namespace wmoge::di
