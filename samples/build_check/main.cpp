// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/compression/build_check.hpp>
#include <wmoge/core/config.hpp>

static_assert(WG_BUILD_DEBUG + WG_BUILD_DEVELOPMENT + WG_BUILD_SHIPPING == 1);

int main() {
    return wmoge::compression::build_check() ? 0 : 1;
}
