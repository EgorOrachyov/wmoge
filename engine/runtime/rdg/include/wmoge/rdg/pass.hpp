// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/flags.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rdg/resources.hpp>
#include <wmoge/rhi/command_buffer.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>

#include <array>

namespace wmoge::rhi {

    class Device;

} // namespace wmoge::rhi

namespace wmoge::rdg {

    namespace detail {

        struct PassNode;

    } // namespace detail

    enum class DepthAccess : u8 {
        ReadOnly, ///< Tests only. The same pass can also read the texture in shaders. Requires LoadOp::Load.
        ReadWrite,
    };

    /**
     * @brief Declares every resource that a pass uses. Valid only inside the setup function.
     * Uses of the same range in one pass may only be combined if all of them read.
     */
    class PassBuilder {
    public:
        PassBuilder(const PassBuilder&)            = delete;
        PassBuilder& operator=(const PassBuilder&) = delete;

        /** @brief Shader reads through a set or the bindless table. */
        WG_ENGINE_API void
        read(TextureRef texture, Flags<rhi::ShaderStage> stages, const rhi::TextureRange& range = {});
        WG_ENGINE_API void read(BufferRef buffer, Flags<rhi::ShaderStage> stages);

        /** @brief Shader writes through a set, including reads of the same range. */
        WG_ENGINE_API void
        write(TextureRef texture, Flags<rhi::ShaderStage> stages, const rhi::TextureRange& range = {});
        WG_ENGINE_API void write(BufferRef buffer, Flags<rhi::ShaderStage> stages);

        /** @brief Render to the first mip. Fill the slots from zero without gaps. The clear color is linear RGBA. */
        WG_ENGINE_API void
        render_target(u32 slot, TextureRef texture, rhi::LoadOp load, const std::array<f32, 4>& clear_color = {});

        /** @brief Use the first mip for depth and stencil. The default clears to the far plane. */
        WG_ENGINE_API void depth_target(
            TextureRef  texture,
            DepthAccess access,
            rhi::LoadOp load,
            f32         clear_depth   = 0.0f,
            u8          clear_stencil = 0
        );

        WG_ENGINE_API void read_index(BufferRef buffer);
        WG_ENGINE_API void read_indirect(BufferRef buffer);

        WG_ENGINE_API void copy_source(TextureRef texture, const rhi::TextureRange& range = {});
        WG_ENGINE_API void copy_source(BufferRef buffer);
        WG_ENGINE_API void copy_destination(TextureRef texture, const rhi::TextureRange& range = {});
        WG_ENGINE_API void copy_destination(BufferRef buffer);

        /** @brief Never remove this pass. */
        WG_ENGINE_API void keep();

    private:
        friend class RenderGraph;

        PassBuilder(RenderGraph& graph, detail::PassNode& pass) noexcept
            : m_graph(graph),
              m_pass(pass) {}

        RenderGraph&      m_graph;
        detail::PassNode& m_pass;
    };

    /**
     * @brief Gives a record function its command buffer and the resources that its pass declared.
     * Undeclared resources are fatal in Debug and Development.
     */
    class PassContext {
    public:
        PassContext(const PassContext&)            = delete;
        PassContext& operator=(const PassContext&) = delete;

        [[nodiscard]] rhi::CommandBuffer& get_command_buffer() const noexcept { return m_command_buffer; }

        [[nodiscard]] WG_ENGINE_API rhi::TextureHandle get_texture(TextureRef texture) const noexcept;
        [[nodiscard]] WG_ENGINE_API rhi::BufferHandle get_buffer(BufferRef buffer) const noexcept;

        /**
         * @brief View for a binding. Pass the same range as in the declaration of the read or write.
         * A part of an imported texture needs a view from the owner of the texture.
         */
        [[nodiscard]] WG_ENGINE_API rhi::TextureViewHandle
        get_view(TextureRef texture, const rhi::TextureRange& range = {}) const noexcept;

        /** @brief Position of the same view in the bindless table. */
        [[nodiscard]] WG_ENGINE_API rhi::TextureIndex
        get_shader_index(TextureRef texture, const rhi::TextureRange& range = {}) const noexcept;

    private:
        friend class RenderGraph;

        PassContext(
            const rhi::Device&      device,
            const detail::PassNode& pass,
            rhi::CommandBuffer&     command_buffer,
            u64                     graph
        ) noexcept
            : m_device(device),
              m_pass(pass),
              m_command_buffer(command_buffer),
              m_graph(graph) {}

        const rhi::Device&      m_device;
        const detail::PassNode& m_pass;
        rhi::CommandBuffer&     m_command_buffer;
        u64                     m_graph;
    };

} // namespace wmoge::rdg
