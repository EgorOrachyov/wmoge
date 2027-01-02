// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "shadow_cache_internal.hpp"

#include <wmoge/math/geometry.hpp>
#include <wmoge/rdg/render_graph.hpp>
#include <wmoge/render/frame_packet.hpp>
#include <wmoge/render/renderer_settings.generated.hpp>
#include <wmoge/rhi/device.hpp>

namespace wmoge::render::detail {

    inline constexpr u32 MAX_VISIBLE_LIGHTS = 256; ///< Bits of a view cell.

    /** @brief Texture that keeps its shadows across frames. */
    struct ShadowTexture {
        rhi::TextureHandle texture;
        rdg::TextureRef    ref; ///< In the graph of the current frame.

        /** @brief Add the texture to a new graph. The first time, create it without any shadow. */
        Status import(rhi::Device& device, rdg::RenderGraph& graph, StringView name, u32 size) noexcept;
        void destroy(rhi::Device& device) noexcept;
    };

    struct LightRecord {
        LightDesc desc;
        LightDesc drawn;            ///< Values for which the shadow was drawn.
        bool      is_alive = false; ///< Applied and not removed.
    };

    /** @brief Point and spot lights of one scene with the cache of their shadows. */
    class SceneLights {
    public:
        explicit SceneLights(Allocator& allocator) noexcept
            : m_lights(allocator),
              m_shadows(allocator) {}

        Status initialize(const RendererSettings& settings) noexcept;
        void destroy(rhi::Device& device) noexcept;

        void set(u32 light, const LightDesc& desc) noexcept;
        void remove(u32 light) noexcept;
        [[nodiscard]] bool is_alive(u32 light) const noexcept { return m_lights[light].is_alive; }

        /** @brief Update the shadows of all lights that reach the bounds of a changed object. */
        void change_object(const Sphere& bounds, bool is_static) noexcept;

        /** @brief Entries selected by the index of the handle. Some are free. */
        [[nodiscard]] Span<LightRecord> get_lights() noexcept { return m_lights.as_span().first(m_index_count); }
        [[nodiscard]] Span<const LightRecord> get_lights() const noexcept {
            return m_lights.as_span().first(m_index_count);
        }

        [[nodiscard]] u32 get_count() const noexcept { return m_count; }
        [[nodiscard]] ShadowCache& get_shadows() noexcept { return m_shadows; }
        [[nodiscard]] const ShadowCache& get_shadows() const noexcept { return m_shadows; }
        [[nodiscard]] u32 get_atlas_size() const noexcept { return m_atlas_size; }

        ShadowTexture static_atlas; ///< Only static objects.
        ShadowTexture final_atlas;  ///< Read by shaders.

    private:
        Array<LightRecord> m_lights;
        ShadowCache        m_shadows;
        u32                m_index_count = 0; ///< One more than the highest index used so far.
        u32                m_count       = 0;
        u32                m_atlas_size  = 0;
    };

    /** @brief Tell whether anything inside the bounds can be lit. */
    [[nodiscard]] bool is_in_range(const LightDesc& light, const Sphere& bounds) noexcept;

    /** @brief Bounds of everything that a light can reach. */
    [[nodiscard]] Sphere get_light_bounds(const LightDesc& light) noexcept;

} // namespace wmoge::render::detail
