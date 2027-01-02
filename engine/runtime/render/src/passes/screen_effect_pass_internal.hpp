// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include "../assets/screen_effects_internal.hpp"
#include "frame_build_internal.hpp"

#include <wmoge/core/containers/fixed_array.hpp>

namespace wmoge::render::detail {

    /** @brief Runs the active screen effects. */
    class ScreenEffectPass {
    public:
        static constexpr u32 MAX_ACTIVE = 16;

        struct Inputs {
            rhi::Extent3D   extent; ///< Of the image.
            rdg::TextureRef depth;
            rdg::TextureRef normal; ///< Null without a G-buffer.
        };

        /** @brief Sort the effects of a frame. The list must stay valid until both calls of `add`. */
        void select(const RenderSystemState& system, Span<const ActiveScreenEffect> effects) noexcept;

        /** @brief Run all effects of one point. Return the same image without any. */
        Status
        add(const FrameBuild& frame,
            ScreenEffectPoint point,
            const Inputs&     inputs,
            rdg::TextureRef&  in_out_image) noexcept;

    private:
        FixedArray<const ActiveScreenEffect*, MAX_ACTIVE> m_active;
        bool                                              m_has_dropped       = false;
        bool                                              m_has_unknown_value = false; ///< Logged only once.
    };

} // namespace wmoge::render::detail
