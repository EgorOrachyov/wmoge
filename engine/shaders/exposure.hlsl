// Conversion between luminance, EV100 and exposure.
#pragma once

static const uint  HISTOGRAM_SIZE = 128;
static const float HISTOGRAM_MIN  = -10.0; // EV100.
static const float HISTOGRAM_MAX  = 22.0;

float get_ev_from_luminance(float luminance) {
    return log2(max(luminance, 1e-6) * 8.0);
}

// Must match `get_exposure_factor` in C++.
float get_exposure_from_ev(float ev) {
    return 1.0 / (1.2 * exp2(ev));
}

float get_ev_from_exposure(float exposure) {
    return -log2(exposure * 1.2);
}
