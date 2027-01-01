// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "view_history_internal.hpp"

#include "../assets/materials_internal.hpp"

#include <wmoge/core/try.hpp>
#include <wmoge/engine/shaders/exposure.generated.hpp>
#include <wmoge/engine/shaders/scene.generated.hpp>

namespace wmoge::render::detail {

    ViewHistory::~ViewHistory() {
        for (const rhi::TextureHandle image : m_images) {
            if (image) {
                m_device.destroy(image);
            }
        }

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
        is_valid    = false;
        m_has_image = false;
    }

    void ViewHistory::set_extent(const rhi::Extent3D& extent) noexcept {
        if (extent == m_extent) {
            return;
        }

        m_extent = extent;
        drop();
        for (rhi::TextureHandle& image : m_images) {
            if (image) {
                m_device.destroy(image);
                image = {};
            }
        }
    }

    Status ViewHistory::import_images(rdg::RenderGraph& graph) noexcept {
        for (rhi::TextureHandle& image : m_images) {
            if (!image) {
                const auto texture = m_device.create_texture({
                    .name   = "image history",
                    .format = LIGHT_FORMAT,
                    .extent = m_extent,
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
            m_old_image = graph.import_texture("old image", m_images[1 - m_index], desc);
        }

        desc.discard = true;
        m_new_image  = graph.import_texture("new image", m_images[m_index], desc);
        return StatusCode::Ok;
    }

    void ViewHistory::end_frame() noexcept {
        m_has_image = static_cast<bool>(m_new_image);
        m_index     = m_has_image ? 1 - m_index : m_index;
        m_old_image = {};
        m_new_image = {};
    }

} // namespace wmoge::render::detail
