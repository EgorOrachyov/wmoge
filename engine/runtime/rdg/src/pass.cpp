// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "graph_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/rdg/pass.hpp>
#include <wmoge/rhi/device.hpp>
#include <wmoge/rhi/format.hpp>
#include <wmoge/rhi/validation.hpp>

namespace wmoge::rdg {

    namespace {

        using detail::GraphAccess;
        using detail::PassNode;
        using detail::ResourceNode;
        using detail::UseNode;

        constexpr rhi::TextureRange FIRST_MIP{.mip_count = 1};

        template<typename Tag>
        [[nodiscard]] const ResourceNode& find_declared(
            [[maybe_unused]] const PassNode& pass,
            [[maybe_unused]] u64             graph,
            ResourceRef<Tag>                 resource
        ) noexcept {
            WG_RDG_CHECK(resource, "Pass '{}' resolves a null reference", pass.name.view());
            WG_RDG_CHECK(
                GraphAccess::get_graph(resource) == graph,
                "Pass '{}' resolves a reference from another graph",
                pass.name.view()
            );
            const ResourceNode& node = *GraphAccess::get_node(resource);
#if WG_ENABLE_ASSERTS
            const UseNode* use = pass.first_use;
            while (use != nullptr && use->resource != &node) {
                use = use->next;
            }

            WG_RDG_CHECK(
                use != nullptr,
                "Pass '{}' resolves '{}' without declaring it",
                pass.name.view(),
                node.name.view()
            );
#endif
            return node;
        }

    } // namespace

    void PassBuilder::read(TextureRef texture, Flags<rhi::ShaderStage> stages, const rhi::TextureRange& range) {
        m_graph.add_use(
            m_pass,
            {
                .resource       = &m_graph.resolve(m_pass, texture),
                .range          = range,
                .state          = rhi::ResourceState::ShaderRead,
                .stages         = stages,
                .needs_contents = true,
            }
        );
    }

    void PassBuilder::read(BufferRef buffer, Flags<rhi::ShaderStage> stages) {
        m_graph.add_use(
            m_pass,
            {
                .resource       = &m_graph.resolve(m_pass, buffer),
                .state          = rhi::ResourceState::ShaderRead,
                .stages         = stages,
                .needs_contents = true,
            }
        );
    }

    void PassBuilder::write(TextureRef texture, Flags<rhi::ShaderStage> stages, const rhi::TextureRange& range) {
        m_graph.add_use(
            m_pass,
            {
                .resource = &m_graph.resolve(m_pass, texture),
                .range    = range,
                .state    = rhi::ResourceState::ShaderWrite,
                .stages   = stages,
            }
        );
    }

    void PassBuilder::write(BufferRef buffer, Flags<rhi::ShaderStage> stages) {
        m_graph.add_use(
            m_pass,
            {
                .resource = &m_graph.resolve(m_pass, buffer),
                .state    = rhi::ResourceState::ShaderWrite,
                .stages   = stages,
            }
        );
    }

    void
    PassBuilder::render_target(u32 slot, TextureRef texture, rhi::LoadOp load, const std::array<f32, 4>& clear_color) {
        ResourceNode& resource = m_graph.resolve(m_pass, texture);
        WG_VERIFY(slot < rhi::MAX_COLOR_TARGETS, "Too many render targets");
        detail::TargetsNode& targets = m_graph.get_targets(m_pass);
        WG_RDG_CHECK(
            targets.color_resources[slot] == nullptr,
            "Pass '{}' sets render target {} twice",
            m_pass.name.view(),
            slot
        );
        targets.colors[slot]          = {.view = {}, .load = load, .clear_color = clear_color};
        targets.color_resources[slot] = &resource;
        ++targets.color_count;
        m_graph.add_use(
            m_pass,
            {
                .resource       = &resource,
                .range          = FIRST_MIP,
                .state          = rhi::ResourceState::RenderTarget,
                .needs_contents = load == rhi::LoadOp::Load,
            }
        );
    }

    void PassBuilder::depth_target(
        TextureRef  texture,
        DepthAccess access,
        rhi::LoadOp load,
        f32         clear_depth,
        u8          clear_stencil
    ) {
        ResourceNode&        resource     = m_graph.resolve(m_pass, texture);
        detail::TargetsNode& targets      = m_graph.get_targets(m_pass);
        const bool           is_read_only = access == DepthAccess::ReadOnly;
        const bool           has_stencil  = rhi::get_format_info(resource.texture_desc.format).has_stencil;
        WG_RDG_CHECK(targets.depth_resource == nullptr, "Pass '{}' sets two depth targets", m_pass.name.view());
        WG_RDG_CHECK(
            !is_read_only || load == rhi::LoadOp::Load,
            "Pass '{}' must load the read-only depth target '{}'",
            m_pass.name.view(),
            resource.name.view()
        );
        targets.depth = {
            .view          = {},
            .depth_load    = load,
            .stencil_load  = has_stencil ? load : rhi::LoadOp::DontCare,
            .stencil_store = has_stencil ? rhi::StoreOp::Store : rhi::StoreOp::DontCare,
            .clear_depth   = clear_depth,
            .clear_stencil = clear_stencil,
            .is_read_only  = is_read_only,
        };
        targets.depth_resource = &resource;
        m_graph.add_use(
            m_pass,
            {
                .resource       = &resource,
                .range          = FIRST_MIP,
                .state          = is_read_only ? rhi::ResourceState::DepthRead : rhi::ResourceState::DepthWrite,
                .needs_contents = load == rhi::LoadOp::Load,
            }
        );
    }

    void PassBuilder::read_index(BufferRef buffer) {
        m_graph.add_use(
            m_pass,
            {
                .resource       = &m_graph.resolve(m_pass, buffer),
                .state          = rhi::ResourceState::IndexBuffer,
                .needs_contents = true,
            }
        );
    }

    void PassBuilder::read_indirect(BufferRef buffer) {
        m_graph.add_use(
            m_pass,
            {
                .resource       = &m_graph.resolve(m_pass, buffer),
                .state          = rhi::ResourceState::IndirectArguments,
                .needs_contents = true,
            }
        );
    }

    void PassBuilder::copy_source(TextureRef texture, const rhi::TextureRange& range) {
        m_graph.add_use(
            m_pass,
            {
                .resource       = &m_graph.resolve(m_pass, texture),
                .range          = range,
                .state          = rhi::ResourceState::CopySource,
                .needs_contents = true,
            }
        );
    }

    void PassBuilder::copy_source(BufferRef buffer) {
        m_graph.add_use(
            m_pass,
            {
                .resource       = &m_graph.resolve(m_pass, buffer),
                .state          = rhi::ResourceState::CopySource,
                .needs_contents = true,
            }
        );
    }

    void PassBuilder::copy_destination(TextureRef texture, const rhi::TextureRange& range) {
        m_graph.add_use(
            m_pass,
            {
                .resource = &m_graph.resolve(m_pass, texture),
                .range    = range,
                .state    = rhi::ResourceState::CopyDestination,
            }
        );
    }

    void PassBuilder::copy_destination(BufferRef buffer) {
        m_graph.add_use(
            m_pass,
            {
                .resource = &m_graph.resolve(m_pass, buffer),
                .state    = rhi::ResourceState::CopyDestination,
            }
        );
    }

    void PassBuilder::keep() {
        m_pass.is_kept = true;
    }

    rhi::TextureHandle PassContext::get_texture(TextureRef texture) const noexcept {
        return find_declared(m_pass, m_graph, texture).texture;
    }

    rhi::BufferHandle PassContext::get_buffer(BufferRef buffer) const noexcept {
        return find_declared(m_pass, m_graph, buffer).buffer;
    }

    rhi::TextureViewHandle PassContext::get_view(TextureRef texture, const rhi::TextureRange& range) const noexcept {
        const ResourceNode& resource = find_declared(m_pass, m_graph, texture);
        WG_ASSERT(rhi::is_valid_range(range, resource.texture_desc), "The range exceeds the texture");
        const rhi::TextureRange resolved = rhi::resolve(range, resource.texture_desc);
        for (const UseNode* use = m_pass.first_use; use != nullptr; use = use->next) {
            if (use->resource != &resource || !detail::is_equal(use->range, resolved)) {
                continue;
            }

            if (detail::is_whole(resolved, resource.texture_desc)) {
                return m_device.get_default_view(resource.texture);
            }

            if (use->view) {
                return use->view;
            }
        }

        WG_RDG_CHECK(
            !resource.is_imported || detail::is_whole(resolved, resource.texture_desc),
            "Pass '{}' needs a view of a part of '{}' from the owner of the texture",
            m_pass.name.view(),
            resource.name.view()
        );
        WG_RDG_CHECK(false, "Pass '{}' did not declare this range of '{}'", m_pass.name.view(), resource.name.view());
        return {};
    }

    rhi::TextureIndex PassContext::get_shader_index(TextureRef texture, const rhi::TextureRange& range) const noexcept {
        return m_device.get_shader_index(get_view(texture, range));
    }

} // namespace wmoge::rdg
