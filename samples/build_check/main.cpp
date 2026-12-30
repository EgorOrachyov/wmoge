// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/compression/build_check.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/profile.hpp>

static_assert(WG_BUILD_DEBUG + WG_BUILD_DEVELOPMENT + WG_BUILD_SHIPPING == 1);

int main() {
    WG_PROFILE_THREAD("Build check");
    WG_PROFILE_FUNCTION();
    bool valid = false;
    {
        WG_PROFILE_SCOPE("Check compression linkage");
        valid = wmoge::compression::build_check();
        WG_PROFILE_VALUE("Linkage verified", valid);
    }
    WG_PROFILE_FRAME();
    return valid ? 0 : 1;
}
