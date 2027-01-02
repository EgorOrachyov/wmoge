// How air and water scatter light.
#pragma once

#include "brdf.hlsl"

// Part of the light that is scattered by an angle, per steradian, by Henyey and Greenstein. The cosine is one if the
// light goes straight on.
float get_phase(float anisotropy, float cosine) {
    const float squared = anisotropy * anisotropy;
    const float base    = max(1.0 + squared - 2.0 * anisotropy * cosine, 1e-4);
    return (1.0 - squared) / (4.0 * PI * base * sqrt(base));
}

// The same for molecules, which are much smaller than the waves of light.
float get_rayleigh_phase(float cosine) {
    return 3.0 / (16.0 * PI) * (1.0 + cosine * cosine);
}
