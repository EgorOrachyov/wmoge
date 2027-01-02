// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

namespace wmoge::ecs {

    class Registry;

} // namespace wmoge::ecs

namespace wmoge::simulation::detail {

    void register_lifetimes(ecs::Registry& registry) noexcept;
    void register_post_process(ecs::Registry& registry) noexcept;
    void register_rendering(ecs::Registry& registry) noexcept;
    void register_transforms(ecs::Registry& registry) noexcept;

} // namespace wmoge::simulation::detail
