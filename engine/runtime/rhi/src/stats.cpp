// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/rhi/stats.hpp>

#include <wmoge/core/config.hpp>
#include <wmoge/core/profile.hpp>

namespace wmoge::rhi {

    void report_stats([[maybe_unused]] const DeviceStats& stats) noexcept {
#if WG_ENABLE_PROFILING && WG_ENABLE_STATS
        WG_PROFILE_VALUE("rhi gpu memory", stats.memory.used[static_cast<usize>(MemoryKind::GpuOnly)]);
        WG_PROFILE_VALUE("rhi upload memory", stats.memory.used[static_cast<usize>(MemoryKind::Upload)]);
        WG_PROFILE_VALUE("rhi readback memory", stats.memory.used[static_cast<usize>(MemoryKind::Readback)]);
        WG_PROFILE_VALUE("rhi frame data", stats.frame_data_used);
        WG_PROFILE_VALUE("rhi bindless textures", stats.sampled_textures);
        WG_PROFILE_VALUE("rhi bindless samplers", stats.samplers);
        WG_PROFILE_VALUE("rhi submissions", stats.submissions);
        WG_PROFILE_VALUE("rhi command buffers", stats.command_buffers);
        WG_PROFILE_VALUE("rhi draws", stats.commands.draws);
        WG_PROFILE_VALUE("rhi dispatches", stats.commands.dispatches);
        WG_PROFILE_VALUE("rhi copies", stats.commands.copies);
        WG_PROFILE_VALUE("rhi barriers", stats.commands.barriers);
        WG_PROFILE_VALUE("rhi resource binds", stats.commands.resource_binds);
#endif
    }

} // namespace wmoge::rhi
