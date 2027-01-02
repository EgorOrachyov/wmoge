// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/panic.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rdg/pass.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/rdg/resources.hpp>
#include <wmoge/rhi/barrier.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/resources.hpp>

#include <array>

#if WG_ENABLE_ASSERTS
    #include <wmoge/core/format.hpp>
#endif

namespace wmoge::rdg::detail {

    struct PassNode;
    struct ResourceNode;

    /** @brief Moves equal cells of one resource to another state. */
    struct TransitionNode {
        ResourceNode*             resource = nullptr;
        rhi::TextureRange         range; ///< Cells, not mips and layers, for a resource with a single cell.
        Flags<rhi::ResourceState> before;
        Flags<rhi::ResourceState> after; ///< Later reads extend it until compilation ends.
        Flags<rhi::ShaderStage>   before_stages;
        Flags<rhi::ShaderStage>   after_stages;
        bool                      discard = false;
        TransitionNode*           next    = nullptr;
    };

    struct CellState {
        Flags<rhi::ResourceState> state;
        Flags<rhi::ShaderStage>   stages;
    };

    /** @brief Progress of one tracked part: a mip of a layer, or a whole buffer or imported texture. */
    struct Cell {
        CellState       current;
        TransitionNode* open          = nullptr; ///< Began the current read state. Null without one.
        bool            has_contents  = false;
        bool            needs_discard = false; ///< The first transition drops the old contents.
    };

    struct ResourceNode {
        GraphName          name;
        bool               is_texture  = false;
        bool               is_imported = false;
        bool               is_reused   = false; ///< An earlier resource of the graph used the same texture.
        bool               has_parts   = false; ///< Some pass uses only a part of the texture.
        rhi::TextureDesc   texture_desc;        ///< Usage derived from the passes.
        rhi::BufferDesc    buffer_desc;
        rhi::TextureHandle texture;
        rhi::BufferHandle  buffer;
        ImportDesc         import;
        u32                pool_index  = 0;
        PassNode*          first_pass  = nullptr; ///< Null if no remaining pass uses it.
        PassNode*          last_pass   = nullptr;
        struct UseNode*    last_reader = nullptr; ///< Reads of the remaining passes.
        Cell*              cells       = nullptr; ///< Ordered by layer, then mip.
        u32                cell_mips   = 1;
        u32                cell_layers = 1;
        ResourceNode*      next        = nullptr;
    };

    /** @brief One declaration of a pass. */
    struct UseNode {
        ResourceNode*             resource = nullptr;
        rhi::TextureRange         range; ///< Resolved. One mip and layer for buffers.
        Flags<rhi::ResourceState> state;
        Flags<rhi::ShaderStage>   stages;
        bool                      needs_contents = false; ///< Earlier contents must exist.
        rhi::TextureViewHandle    view;                   ///< Set for shader uses of a part.
        UseNode*                  next        = nullptr;
        UseNode*                  next_reader = nullptr;

        [[nodiscard]] bool is_read_only() const noexcept { return rhi::READ_STATES.has_all(state); }

        /** @brief Whether the results of earlier passes matter. Shader writes can read as well. */
        [[nodiscard]] bool can_read() const noexcept {
            return needs_contents || state.has(rhi::ResourceState::ShaderWrite);
        }
    };

    struct TargetsNode {
        std::array<rhi::ColorAttachment, rhi::MAX_COLOR_TARGETS> colors{};
        std::array<ResourceNode*, rhi::MAX_COLOR_TARGETS>        color_resources{};
        u32                                                      color_count = 0;
        rhi::DepthAttachment                                     depth;
        ResourceNode*                                            depth_resource = nullptr;
    };

    struct PassNode {
        GraphName                name;
        const void*              function  = nullptr;
        RecordFunction           record    = nullptr;
        UseNode*                 first_use = nullptr;
        UseNode*                 last_use  = nullptr;
        TargetsNode*             targets   = nullptr;
        bool                     is_kept   = false;
        bool                     is_used   = false; ///< Set by compilation.
        TransitionList           transitions;
        Span<const rhi::Barrier> barriers;
        PassNode*                previous = nullptr;
        PassNode*                next     = nullptr;
    };

    struct BatchNode {
        const PassNode* first_pass = nullptr;
        u32             pass_count = 0; ///< Without removed passes.
    };

    /** @brief Opens references to the implementation. */
    struct GraphAccess {
        template<typename Tag>
        [[nodiscard]] static ResourceRef<Tag> make_ref(ResourceNode& node, u64 graph) noexcept {
            return {&node, graph};
        }

        template<typename Tag>
        [[nodiscard]] static ResourceNode* get_node(ResourceRef<Tag> resource) noexcept {
            return resource.m_node;
        }

        template<typename Tag>
        [[nodiscard]] static u64 get_graph(ResourceRef<Tag> resource) noexcept {
            return resource.m_graph;
        }
    };

    [[nodiscard]] inline bool overlaps(const rhi::TextureRange& lhs, const rhi::TextureRange& rhs) noexcept {
        return lhs.base_mip < rhs.base_mip + rhs.mip_count && rhs.base_mip < lhs.base_mip + lhs.mip_count
               && lhs.base_layer < rhs.base_layer + rhs.layer_count
               && rhs.base_layer < lhs.base_layer + lhs.layer_count;
    }

    [[nodiscard]] inline bool is_equal(const rhi::TextureRange& lhs, const rhi::TextureRange& rhs) noexcept {
        return lhs.base_mip == rhs.base_mip && lhs.mip_count == rhs.mip_count && lhs.base_layer == rhs.base_layer
               && lhs.layer_count == rhs.layer_count;
    }

    [[nodiscard]] inline bool is_whole(const rhi::TextureRange& range, const rhi::TextureDesc& texture) noexcept {
        return range.mip_count == texture.mip_count && range.layer_count == texture.layer_count;
    }

#if WG_ENABLE_ASSERTS
    /** @brief Stop with a message that names the pass and the resource. */
    template<typename... Args>
    [[noreturn]] void fail(FormatString<Args...> pattern, Args&&... args) noexcept {
        char       text[512];
        const auto message = try_format_to(Span<char>(text), pattern, std::forward<Args>(args)...);
        WG_PANIC(message ? message.value() : StringView("Wrong use of the render graph"));
    }
#endif

} // namespace wmoge::rdg::detail

/** @brief Fatal in Debug and Development. Compiled out in Shipping. */
#if WG_ENABLE_ASSERTS
    #define WG_RDG_CHECK(condition, ...)                                                                               \
        do {                                                                                                           \
            if (!(condition)) [[unlikely]] {                                                                           \
                ::wmoge::rdg::detail::fail(__VA_ARGS__);                                                               \
            }                                                                                                          \
        } while (false)
#else
    #define WG_RDG_CHECK(...) static_cast<void>(0)
#endif
