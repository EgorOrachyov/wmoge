// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/resources.hpp>

#include <array>

/** @brief Regions of command buffers are measured for Tracy and for Device::get_region_times. */
#define WG_RHI_MEASURES_REGIONS (WG_ENABLE_PROFILING || WG_ENABLE_NON_RETAIL)

namespace wmoge::rhi {

    /** @brief Bytes of GPU memory. Available in every build. */
    struct MemoryStats {
        std::array<u64, static_cast<usize>(MemoryKind::Count)> used{};     ///< Indexed by MemoryKind.
        u64                                                    budget = 0; ///< Current limit for the sum.
    };

    /** @brief Number of recorded commands. An indirect call counts once, whatever the GPU executes. */
    struct CommandStats {
        u32 draws          = 0;
        u32 dispatches     = 0;
        u32 copies         = 0; ///< Including fill_buffer.
        u32 barriers       = 0; ///< Single barriers, not calls.
        u32 resource_binds = 0; ///< Calls of bind_resources. Should grow with passes, never with objects.

        constexpr CommandStats& operator+=(const CommandStats& other) noexcept {
            draws += other.draws;
            dispatches += other.dispatches;
            copies += other.copies;
            barriers += other.barriers;
            resource_binds += other.resource_binds;
            return *this;
        }
    };

    /** @brief Work submitted during one frame and the state at its end. */
    struct DeviceStats {
        MemoryStats  memory;
        CommandStats commands; ///< Submitted command buffers only.
        u32          submissions      = 0;
        u32          command_buffers  = 0;
        u32          sampled_textures = 0; ///< Used slots of the bindless texture table, without the fallback.
        u32          samplers         = 0; ///< Used slots of the bindless sampler table, without the fallback.
        u64          frame_data_used  = 0; ///< Bytes including alignment.
    };

    /** @brief Time that the GPU needed for one region. Regions that run at the same time overlap. */
    struct RegionTime {
        FixedString<63> name;
        u32             depth        = 0; ///< Number of regions around this one in the same command buffer.
        f32             milliseconds = 0.0f;
    };

    struct UploaderStats {
        u64 staging_used   = 0; ///< Bytes of all reserved blocks including alignment.
        u32 block_count    = 0; ///< Reserved blocks, including those of unfinished uploads.
        u64 uploaded_bytes = 0; ///< Bytes of all blocks submitted to the GPU since initialization.
    };

    /** @brief Send the statistics to Core profiling. Every backend calls this once at the end of each frame. */
    WG_ENGINE_API void report_stats(const DeviceStats& stats) noexcept;

} // namespace wmoge::rhi
