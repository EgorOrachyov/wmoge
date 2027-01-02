// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/di/service_registry.hpp>

#include "diagnostics_internal.hpp"

#include <wmoge/core/try.hpp>

namespace wmoge::di {

    namespace {

        constexpr usize MAX_ERRORS = 64;

    } // namespace

    constinit LogCategory LOG_DI{"DI"};

    detail::OriginText detail::describe_origin([[maybe_unused]] const ServiceOrigin& origin) noexcept {
        OriginText text;
#if WG_ENABLE_NON_RETAIL
        StringView  file  = origin.file_name();
        const usize slash = file.find_last_of("/\\");
        if (slash != StringView::npos) {
            file.remove_prefix(slash + 1);
        }
        if (!try_format_to(text, " at {}:{}", file, origin.line())) {
            text.clear();
        }
#endif
        return text;
    }

    Status ServiceRegistry::initialize(ServiceRegistryDesc desc) noexcept {
        WG_VERIFY(!m_bindings.capacity(), "Service registry is already initialized");
        if (!desc.max_bindings || desc.max_bindings == detail::NO_INDEX) {
            return StatusCode::InvalidArgument;
        }

        const auto reserve = [&]() -> Status {
            WG_TRY(m_bindings.try_reserve(desc.max_bindings, WG_ALLOC_META("service bindings")));
            WG_TRY(m_dependencies.try_reserve(desc.max_dependencies, WG_ALLOC_META("service dependencies")));
            WG_TRY(m_roots.try_reserve(desc.max_bindings, WG_ALLOC_META("service roots")));
            WG_TRY(m_errors.try_reserve(MAX_ERRORS, WG_ALLOC_META("service registration errors")));
            if (desc.value_bytes) {
                m_value_storage = m_allocator.try_allocate(desc.value_bytes, WG_ALLOC_META("service startup values"));
                if (!m_value_storage) {
                    return StatusCode::OutOfMemory;
                }
            }
            return StatusCode::Ok;
        };

        const Status status = reserve();
        if (!status) {
            release();
            return status;
        }

        m_values.reset(MemoryBlock{static_cast<byte*>(m_value_storage), desc.value_bytes});
        return StatusCode::Ok;
    }

    void ServiceRegistry::release() noexcept {
        for (auto& binding : m_bindings) {
            if (binding.descriptor) {
                binding.destroy_descriptor(binding.descriptor);
            }
        }

        m_bindings.release();
        m_dependencies.release();
        m_roots.release();
        m_errors.release();
        m_values.reset(MemoryBlock{});
        m_allocator.deallocate(m_value_storage);
        m_value_storage  = nullptr;
        m_dropped_errors = 0;
        m_over_capacity  = false;
        m_sealed         = false;
    }

    detail::Binding* ServiceRegistry::add_binding(const detail::ServiceKey& key, ServiceOrigin origin) noexcept {
        verify_open();
        const u32 index = find_binding(key.id);
        if (index != detail::NO_INDEX) {
            const auto& existing = m_bindings[index];
            const auto  kind     = existing.key.name == key.name ? detail::RegistrationErrorKind::DuplicateBinding
                                                                 : detail::RegistrationErrorKind::NameCollision;
            add_error({kind, key.name, existing.key.name, origin, existing.origin});
            return nullptr;
        }

        if (m_bindings.full()) {
            m_over_capacity = true;
            add_error({detail::RegistrationErrorKind::BindingCapacity, key.name, {}, origin, {}});
            return nullptr;
        }

        auto& binding  = m_bindings.emplace_back();
        binding.key    = key;
        binding.origin = origin;
        return &binding;
    }

    detail::Binding* ServiceRegistry::replace_binding(const detail::ServiceKey& key, ServiceOrigin origin) noexcept {
        verify_open();
        const u32 index = find_binding(key.id);
        if (index == detail::NO_INDEX) {
            add_error({detail::RegistrationErrorKind::MissingReplacementTarget, key.name, {}, origin, {}});
            return nullptr;
        }

        auto& binding = m_bindings[index];
        if (binding.key.name != key.name) {
            add_error(
                {detail::RegistrationErrorKind::NameCollision, key.name, binding.key.name, origin, binding.origin}
            );
            return nullptr;
        }

        if (binding.replaced) {
            add_error({detail::RegistrationErrorKind::RepeatedReplacement, key.name, key.name, origin, binding.origin});
            return nullptr;
        }

        if (binding.descriptor) {
            binding.destroy_descriptor(binding.descriptor);
        }

        binding          = {};
        binding.key      = key;
        binding.origin   = origin;
        binding.replaced = true;
        return &binding;
    }

    void ServiceRegistry::add_root(const detail::ServiceKey& key, ServiceOrigin origin) noexcept {
        verify_open();
        for (const auto& root : m_roots) {
            if (root.key.id == key.id && root.key.name == key.name) {
                return;
            }
        }

        if (!m_roots.try_push_back({key, origin})) {
            m_over_capacity = true;
            add_error({detail::RegistrationErrorKind::RootCapacity, key.name, {}, origin, {}});
        }
    }

    void
    ServiceRegistry::set_dependencies(detail::Binding& binding, Span<const detail::Dependency> dependencies) noexcept {
        verify_open();
        const usize first = m_dependencies.size();
        if (!m_dependencies.try_append(dependencies)) {
            m_over_capacity = true;
            add_error({detail::RegistrationErrorKind::DependencyCapacity, binding.key.name, {}, binding.origin, {}});
            return;
        }

        binding.first_dependency = static_cast<u32>(first);
        binding.dependency_count = static_cast<u32>(dependencies.size());
    }

    void* ServiceRegistry::allocate_value(const detail::Binding& binding, usize size, usize alignment) noexcept {
        verify_open();
        void* storage = m_values.try_allocate(size, alignment);
        if (!storage) {
            m_over_capacity = true;
            add_error({detail::RegistrationErrorKind::ValueCapacity, binding.key.name, {}, binding.origin, {}});
        }
        return storage;
    }

    u32 ServiceRegistry::find_binding(StringId id) const noexcept {
        for (usize i = 0; i < m_bindings.size(); ++i) {
            if (m_bindings[i].key.id == id) {
                return static_cast<u32>(i);
            }
        }
        return detail::NO_INDEX;
    }

    void ServiceRegistry::verify_open() const noexcept {
        WG_VERIFY(m_bindings.capacity(), "Service registry is not initialized");
        WG_VERIFY(!m_sealed, "Service registry is sealed after construction");
    }

    void ServiceRegistry::add_error(const detail::RegistrationError& error) noexcept {
        if (!m_errors.try_push_back(error)) {
            ++m_dropped_errors;
        }
    }

} // namespace wmoge::di
