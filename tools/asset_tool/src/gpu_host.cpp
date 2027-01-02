// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "gpu_host.hpp"

#include <wmoge/core/format.hpp>
#include <wmoge/core/memory/memory_domain.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/rhi/rhi_services.hpp>
#include <wmoge/rhi_vulkan/rhi_vulkan_services.hpp>

namespace wmoge::asset_tool {

    namespace {

        class VulkanHost final : public cooking::GpuHost {
        public:
            ~VulkanHost() override { m_lifecycle.shutdown(); }

            Status initialize() {
                const auto domain = memory::register_domain({.name = "gpu baking"});
                if (!domain) {
                    return domain.status();
                }

                if (const Status status = m_registry.initialize({}); !status) {
                    return status;
                }

                rhi_vulkan::register_services(
                    m_registry,
                    {.memory_domain = domain.value(), .needs_presentation = false}
                );
                m_registry.require<rhi::Device>();
                if (const Status status = m_container.construct(m_registry); !status) {
                    return status;
                }

                return m_lifecycle.initialize(m_registry, m_container);
            }

            [[nodiscard]] rhi::Device& get_device() noexcept override { return m_container.get<rhi::Device>(); }

        private:
            SystemAllocator      m_allocator;
            di::ServiceRegistry  m_registry{m_allocator};
            di::ServiceContainer m_container{m_allocator};
            di::ServiceLifecycle m_lifecycle{m_allocator};
        };

    } // namespace

    std::unique_ptr<cooking::GpuHost> create_gpu_host(std::string& out_error) {
        auto host = std::make_unique<VulkanHost>();
        if (const Status status = host->initialize(); !status) {
            out_error = status == StatusCode::Unsupported ? "there is no GPU with Vulkan 1.3 and the required features"
                                                          : fmt::format("the GPU does not start: {}", status);
            return nullptr;
        }

        return host;
    }

} // namespace wmoge::asset_tool
