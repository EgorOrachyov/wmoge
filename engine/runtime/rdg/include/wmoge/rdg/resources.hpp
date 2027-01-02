// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/barrier.hpp>
#include <wmoge/rhi/format.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>

namespace wmoge::rdg {

    class RenderGraph;

    namespace detail {

        struct GraphAccess;
        struct ResourceNode;

    } // namespace detail

    /**
     * @brief Name of a pass or resource, borrowed until the graph begins its next frame.
     * Empty in Shipping without profiling, so the text is not part of the game.
     */
    class GraphName {
    public:
        constexpr GraphName() noexcept = default;

        constexpr GraphName(const char* name) noexcept
            : GraphName(StringView(name)) {}

        constexpr GraphName([[maybe_unused]] StringView name) noexcept {
#if WG_ENABLE_NON_RETAIL || WG_ENABLE_PROFILING
            m_name = name;
#endif
        }

        [[nodiscard]] constexpr StringView view() const noexcept {
#if WG_ENABLE_NON_RETAIL || WG_ENABLE_PROFILING
            return m_name;
#else
            return {};
#endif
        }

    private:
#if WG_ENABLE_NON_RETAIL || WG_ENABLE_PROFILING
        StringView m_name;
#endif
    };

    /** @brief Resource of one graph and frame. Never store it. */
    template<typename Tag>
    class ResourceRef {
    public:
        constexpr ResourceRef() noexcept = default;

        constexpr bool operator==(const ResourceRef&) const noexcept = default;
        constexpr explicit operator bool() const noexcept { return m_node != nullptr; }

    private:
        friend struct detail::GraphAccess;

        constexpr ResourceRef(detail::ResourceNode* node, u64 graph) noexcept
            : m_node(node),
              m_graph(graph) {}

        detail::ResourceNode* m_node  = nullptr;
        u64                   m_graph = 0; ///< Identifies the frame of one graph.
    };

    using TextureRef = ResourceRef<rhi::Texture>;
    using BufferRef  = ResourceRef<rhi::Buffer>;

    /** @brief Temporary texture. Its usage follows from the passes. */
    struct TextureDesc {
        rhi::TextureType type   = rhi::TextureType::Texture2D;
        rhi::Format      format = rhi::Format::Undefined;
        rhi::Extent3D    extent;
        u32              mip_count   = 1;
        u32              layer_count = 1;
    };

    /** @brief Temporary buffer in GpuOnly memory. Its usage follows from the passes. */
    struct BufferDesc {
        u64 size = 0; ///< Bytes. The actual buffer can be larger.
    };

    /** @brief States of an imported resource as a whole. Name the stages of shader states. */
    struct ImportDesc {
        Flags<rhi::ResourceState> before; ///< Undefined only for new resources and acquired swapchain images.
        Flags<rhi::ResourceState> after;  ///< Never Undefined.
        Flags<rhi::ShaderStage>   before_stages;
        Flags<rhi::ShaderStage>   after_stages;
        bool                      discard = false; ///< Drop the contents, but wait for earlier work in `before`.
    };

} // namespace wmoge::rdg
