// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/cooking/gpu_worker.hpp>

#include <memory>
#include <string>

namespace wmoge::asset_tool {

    /** @brief Start the first suitable GPU without a window. Return null and the reason if there is none. */
    [[nodiscard]] std::unique_ptr<cooking::GpuHost> create_gpu_host(std::string& out_error);

} // namespace wmoge::asset_tool
