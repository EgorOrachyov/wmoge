// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../assets/materials_internal.hpp"
#include "../scene/record_upload_internal.hpp"

#include <wmoge/math/mat.hpp>
#include <wmoge/math/vec.hpp>

namespace wmoge::render::detail {

    struct CloudImages {
        rdg::TextureRef light;
        rdg::TextureRef distance;
    };

    /** @brief The last result of an effect and the one of the current frame. */
    class HistoryImages {
    public:
        /** @brief Forget the last result. */
        void drop() noexcept { m_has_image = false; }
        void destroy(rhi::Device& device) noexcept;

        /** @brief Add both images to the graph and create them first if necessary. */
        Status import(
            rdg::RenderGraph&    graph,
            rhi::Device&         device,
            StringView           name,
            const rhi::Extent3D& extent,
            rhi::Format          format = LIGHT_FORMAT
        ) noexcept;

        /** @brief Finish a frame. The new image becomes the old one if it was imported. */
        void end_frame() noexcept;

        [[nodiscard]] rdg::TextureRef get_old() const noexcept { return m_old; }
        [[nodiscard]] rdg::TextureRef get_new() const noexcept { return m_new; }

    private:
        rhi::TextureHandle m_images[2];
        u32                m_index     = 0; ///< Image to write.
        bool               m_has_image = false;
        rdg::TextureRef    m_old;
        rdg::TextureRef    m_new;
    };

    /**
     * @brief What a renderer remembers about its earlier images.
     * Without textures and buffers, it can also serve for a single image.
     */
    class ViewHistory {
    public:
        explicit ViewHistory(rhi::Device& device) noexcept
            : m_device(device) {}
        ~ViewHistory();

        ViewHistory(const ViewHistory&)            = delete;
        ViewHistory& operator=(const ViewHistory&) = delete;

        /** @brief Create the buffers for automatic exposure. */
        Status initialize() noexcept;

        /** @brief Start again, for example after a cut. Nothing seems to move in the next image. */
        void drop() noexcept;

        /** @brief Use another size. Drops the history if it changed. */
        void set_extent(const rhi::Extent3D& extent) noexcept;

        /** @brief Add the images to the graph and create them first if necessary. */
        Status import_images(rdg::RenderGraph& graph) noexcept;
        Status import_reflections(rdg::RenderGraph& graph) noexcept;
        Status import_clouds(rdg::RenderGraph& graph) noexcept;
        Status import_fog(rdg::RenderGraph& graph, const Vec3u& grid_size) noexcept;

        /** @brief Return the previous image with depth as alpha, or null if there is none. */
        [[nodiscard]] rdg::TextureRef get_old_image() const noexcept { return m_images.get_old(); }

        /** @brief Return the image that the current frame writes. */
        [[nodiscard]] rdg::TextureRef get_new_image() const noexcept { return m_images.get_new(); }

        /** @brief Return the previous reflections at half resolution, or null if there are none. */
        [[nodiscard]] rdg::TextureRef get_old_reflections() const noexcept { return m_reflections.get_old(); }
        [[nodiscard]] rdg::TextureRef get_new_reflections() const noexcept { return m_reflections.get_new(); }

        /** @brief Return the light in each cell of the previous fog, or null if there is none. */
        [[nodiscard]] rdg::TextureRef get_old_fog() const noexcept { return m_fog.get_old(); }
        [[nodiscard]] rdg::TextureRef get_new_fog() const noexcept { return m_fog.get_new(); }

        /** @brief Return the previous clouds at half resolution, or empty images if there are none. */
        [[nodiscard]] CloudImages get_old_clouds() const noexcept {
            return {m_clouds.get_old(), m_distances.get_old()};
        }
        [[nodiscard]] CloudImages get_new_clouds() const noexcept {
            return {m_clouds.get_new(), m_distances.get_new()};
        }

        void end_frame() noexcept;

    public:
        Mat4 clip_from_world; ///< Without jitter.
        f32  exposure           = 1.0f;
        bool is_valid           = false;
        bool has_state_exposure = false; ///< Only `exposure_state` knows the exposure of the last image.

        PersistentBuffer exposure_state; ///< One `ExposureState`.
        PersistentBuffer view;           ///< `View` with an exposure that only the GPU knows.

    private:
        rhi::Device&  m_device;
        rhi::Extent3D m_extent;
        HistoryImages m_images;
        HistoryImages m_reflections;
        HistoryImages m_clouds;
        HistoryImages m_distances; ///< Of the clouds.
        HistoryImages m_fog;
        Vec3u         m_fog_size;
    };

} // namespace wmoge::render::detail
