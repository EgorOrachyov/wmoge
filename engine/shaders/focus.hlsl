// Blur of a lens that is focused at one distance.
#pragma once

// Radius of the blur as a part of the image height. Negative in front of the focus. Nothing lies behind the sky.
float get_blur_radius(float depth, float strength, float focus_depth) {
    return strength * (1.0 - depth / focus_depth);
}
