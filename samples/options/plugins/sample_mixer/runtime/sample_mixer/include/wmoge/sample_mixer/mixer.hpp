// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/di/service_traits.hpp>

namespace wmoge::sample_mixer {

    /** @brief Stands in for a real service. Programs use it without linking the plugin. */
    class Mixer {
    public:
        virtual ~Mixer() = default;

        virtual void set_volume(u32 percent) noexcept                = 0;
        [[nodiscard]] virtual u32 get_volume() const noexcept        = 0;
        [[nodiscard]] virtual u32 get_channel_count() const noexcept = 0;
    };

} // namespace wmoge::sample_mixer

template<>
struct wmoge::di::ServiceTraits<wmoge::sample_mixer::Mixer> {
    static constexpr StringView NAME = "sample_mixer.mixer";
};
