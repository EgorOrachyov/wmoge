// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "mesh_shapes.hpp"

#include <wmoge/core/log.hpp>
#include <wmoge/core/memory/system_allocator.hpp>
#include <wmoge/di/service_container.hpp>
#include <wmoge/di/service_lifecycle.hpp>
#include <wmoge/di/service_registry.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/render_system.hpp>
#include <wmoge/rhi/device.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <vector>

namespace wmoge::render::test {

    /** @brief Counts warnings and errors, so that every validation message fails its test. */
    class CountingSink final : public LogSink {
    public:
        void write(const LogMessage& message) noexcept override;

        u32 count = 0;
    };

    /** @brief Image on the CPU with 8 bits per channel. */
    struct Image {
        struct Pixel {
            u8 r = 0;
            u8 g = 0;
            u8 b = 0;
            u8 a = 0;
        };

        u32                width  = 0;
        u32                height = 0;
        std::vector<Pixel> pixels;

        [[nodiscard]] Pixel get(u32 x, u32 y) const { return pixels[y * width + x]; }

        /** @brief Write a file for a look at the image if the working directory has a folder `test_images`. */
        void save(const char* name) const;
    };

    /** @brief Sum of red, green and blue. */
    [[nodiscard]] i32 get_brightness(const Image::Pixel& pixel);

    /** @brief Average value of all channels. */
    [[nodiscard]] f64 get_average(const Image& image);

    /** @brief Average difference of all channels. */
    [[nodiscard]] f64 get_difference(const Image& lhs, const Image& rhs);

    /** @brief Average square of all differences, which counts wrong edges more than small errors. */
    [[nodiscard]] f64 get_squared_difference(const Image& lhs, const Image& rhs);

    [[nodiscard]] i32 get_largest_difference(const Image& lhs, const Image& rhs);

    /** @brief Renders on a real GPU and reads the results. Skipped without a GPU or compiled engine shaders. */
    class ImageTest : public ::testing::Test {
    protected:
        static constexpr u32 SIZE = 128;

        void SetUp() override;
        void TearDown() override;

        [[nodiscard]] virtual RenderSystemDesc get_system_desc() const;

        [[nodiscard]] Handle<Mesh> create_mesh(const Shape& shape);
        [[nodiscard]] Handle<MaterialInstance>
        create_material(const EngineMaterialDesc& desc, const EngineMaterialValues& values);
        InstanceHandle add(Handle<Mesh> mesh, Handle<MaterialInstance> material, const Affine3& transform);

        /** @brief Replace the target of 128 x 128 pixels by a smaller one. */
        void create_target(u32 size);

        /** @brief Apply the written packet and render one frame. */
        [[nodiscard]] Image render(RendererHandle renderer);

        /** @brief Record commands that run before those of the next graph. */
        [[nodiscard]] rhi::CommandBuffer& begin_commands();
        Status submit_commands();

        SystemAllocator                   m_allocator;
        CountingSink                      m_sink;
        di::ServiceRegistry               m_registry{m_allocator};
        di::ServiceContainer              m_container{m_allocator};
        di::ServiceLifecycle              m_lifecycle{m_allocator};
        std::vector<u64>                  m_library;
        rhi::Device*                      m_device   = nullptr;
        rhi::Uploader*                    m_uploader = nullptr;
        rhi::CommandBuffer*               m_commands = nullptr;
        std::unique_ptr<RenderSystem>     m_system;
        std::unique_ptr<rdg::RenderGraph> m_graph;
        SceneHandle                       m_scene_handle;
        RenderScene*                      m_scene = nullptr;
        rhi::TextureHandle                m_target;
        rhi::BufferHandle                 m_readback;
        u32                               m_target_size   = SIZE;
        bool                              m_is_new_target = true;
        bool                              m_is_first      = true; ///< No image yet.

        Camera                         m_camera{.world_from_camera = make_translation({0.0f, 0.0f, 5.0f})};
        RendererSettings               m_live_settings; ///< Without antialiasing.
        PostProcessSettings            m_post_process;  ///< Without all optional effects.
        ColorTableBlend                m_color_table_blend;
        Span<const ActiveScreenEffect> m_screen_effects;
        bool                           m_is_cut = false; ///< Only for the next image.
        FrameTime                      m_time{.seconds = 0.0, .delta = 1.0f / 60.0f};
#if WG_ENABLE_NON_RETAIL
        Span<const debug_ui::DebugQuad> m_debug_quads; ///< Drawn after the renderer.
#endif
    };

} // namespace wmoge::render::test
