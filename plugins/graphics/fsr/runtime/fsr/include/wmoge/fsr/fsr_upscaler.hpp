// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/span.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/fsr/export.hpp>
#include <wmoge/render/upscaler.hpp>

namespace wmoge::fsr {

    /**
     * @brief Return the upscaler of AMD FSR 3.1 for RenderSystem::set_upscaler.
     * @param shaders Library `fsr.wgshaders`. Borrowed until the render system shuts down. Aligned to 8 bytes.
     */
    [[nodiscard]] WG_FSR_API render::UpscalerType get_upscaler_type(Span<const byte> shaders) noexcept;

} // namespace wmoge::fsr
