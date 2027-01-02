// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/resources.hpp>

namespace wmoge::shader {

    /** @brief Identifies a pass in a library. Generated headers define one constant per pass. */
    struct PassId {
        StringView shader;
        StringView pass;
        u64        interface_hash = 0; ///< Detects a library that does not match the C++ code.
    };

    /** @brief Buffer member of a generated binding set. The range starts at a multiple of BUFFER_BINDING_ALIGNMENT. */
    struct BufferRange {
        rhi::BufferHandle buffer;
        u64               offset = 0;
        u64               size   = rhi::WHOLE_SIZE;
    };

} // namespace wmoge::shader
