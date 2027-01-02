// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "view_history_internal.hpp"

#include "../assets/materials_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/exposure.generated.hpp>
#include <wmoge/engine/shaders/scene.generated.hpp>

namespace wmoge::render::detail {

    void HistoryImages::destroy(rhi::Device& device) noexcept {
        drop();
        for (rhi::TextureHandle& image : m_images) {
            if (image) {
                device.destroy(image);
                image = {};
            }
        }
    }

    Status HistoryImages::import(
        rdg::RenderGraph&    graph,
        rhi::Device&         device,
        StringView           name,
        const rhi::Extent3D& extent,
        rhi::Format          format
    ) noexcept {
        for (rhi::TextureHandle& image : m_images) {
            if (!image) {
                const auto texture = device.create_texture({
                    .name   = name,
                    .type   = extent.depth > 1 ? rhi::TextureType::Texture3D : rhi::TextureType::Texture2D,
                    .format = format,
                    .extent = extent,
                    .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::Writable,
                });
                WG_TRY(texture.status());
                image = texture.value();
            }
        }

        // Earlier passes may still read the image that is written now.
        constexpr Flags<rhi::ShaderStage> STAGES = rhi::ShaderStage::Pixel | rhi::ShaderStage::Compute;
        rdg::ImportDesc                   desc{
            .before        = rhi::ResourceState::ShaderRead,
            .after         = rhi::ResourceState::ShaderRead,
            .before_stages = STAGES,
            .after_stages  = STAGES,
        };
        if (m_has_image) {
            m_old = graph.import_texture(name, m_images[1 - m_index], desc);
        }

        desc.discard = true;
        m_new        = graph.import_texture(name, m_images[m_index], desc);
        return StatusCode::Ok;
    }

    void HistoryImages::end_frame() noexcept {
        m_has_image = static_cast<bool>(m_new);
        m_index     = m_has_image ? 1 - m_index : m_index;
        m_old       = {};
        m_new       = {};
    }

    ViewHistory::~ViewHistory() {
        m_images.destroy(m_device);
        m_reflections.destroy(m_device);
        m_clouds.destroy(m_device);
        m_distances.destroy(m_device);
        m_fog.destroy(m_device);
        exposure_state.destroy(m_device);
        view.destroy(m_device);
    }

    Status ViewHistory::initialize() noexcept {
        WG_TRY(
            exposure_state
                .create(m_device, "exposure", sizeof(shaders::exposure::ExposureState), rhi::BufferUsage::CopySource)
        );
        return view.create(m_device, "view", sizeof(shaders::scene::View));
    }

    void ViewHistory::drop() noexcept {
        is_valid = false;
        m_images.drop();
        m_reflections.drop();
        m_clouds.drop();
        m_distances.drop();
        m_fog.drop();
    }

    void ViewHistory::set_extent(const rhi::Extent3D& extent) noexcept {
        if (extent == m_extent) {
            return;
        }

        m_extent = extent;
        drop();
        m_images.destroy(m_device);
        m_reflections.destroy(m_device);
        m_clouds.destroy(m_device);
        m_distances.destroy(m_device);
    }

    Status ViewHistory::import_images(rdg::RenderGraph& graph) noexcept {
        return m_images.import(graph, m_device, "image history", m_extent);
    }

    Status ViewHistory::import_reflections(rdg::RenderGraph& graph) noexcept {
        const rhi::Extent3D half{.width = (m_extent.width + 1) / 2, .height = (m_extent.height + 1) / 2};
        return m_reflections.import(graph, m_device, "reflection history", half);
    }

    Status ViewHistory::import_clouds(rdg::RenderGraph& graph) noexcept {
        const rhi::Extent3D half{.width = (m_extent.width + 1) / 2, .height = (m_extent.height + 1) / 2};
        WG_TRY(m_clouds.import(graph, m_device, "cloud history", half));
        return m_distances.import(graph, m_device, "cloud distance history", half, rhi::Format::R16Float);
    }

    Status ViewHistory::import_fog(rdg::RenderGraph& graph, const Vec3u& grid_size) noexcept {
        if (grid_size != m_fog_size) {
            m_fog_size = grid_size;
            m_fog.drop();
            m_fog.destroy(m_device);
        }

        const rhi::Extent3D extent{.width = grid_size.x, .height = grid_size.y, .depth = grid_size.z};
        return m_fog.import(graph, m_device, "fog history", extent);
    }

    void ViewHistory::end_frame() noexcept {
        m_images.end_frame();
        m_reflections.end_frame();
        m_clouds.end_frame();
        m_distances.end_frame();
        m_fog.end_frame();
    }

} // namespace wmoge::render::detail
