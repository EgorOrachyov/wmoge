// Connects the unmodified algorithm of AMD with the textures of the engine. Each shader defines the functions that
// load and store its textures, with the names that the headers in deps/fidelityfx expect.
// Reads outside of a texture are undefined in Vulkan, so all loads stay inside.
#pragma once

#define FFX_GPU 1
#define FFX_HLSL 1
#define FFX_HLSL_SM 66
#define FFX_HALF 0
#define FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT 1
#define FFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS 1
#define FFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS 0
#define FFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH 1
#define FFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING 1 // The result is the history, so nothing is stored twice.
#define FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE 2
#define FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE 0

#pragma dxc diagnostic ignored "-Wundef"
#pragma dxc diagnostic ignored "-Wambig-lit-shift"
#include "ffx_core.h"

// Changes of the size drop the history, so the sizes of both images are the same.
int2 RenderSize() {
    return int2(constants.size);
}

int2 PreviousFrameRenderSize() {
    return int2(constants.size);
}

int2 MaxRenderSize() {
    return int2(constants.size);
}

int2 UpscaleSize() {
    return int2(constants.output_size);
}

int2 PreviousFrameUpscaleSize() {
    return int2(constants.output_size);
}

int2 MaxUpscaleSize() {
    return int2(constants.output_size);
}

float2 Jitter() {
    return constants.jitter;
}

float2 PreviousFrameJitter() {
    return constants.previous_jitter;
}

float2 DownscaleFactor() {
    return float2(constants.size) / float2(constants.output_size);
}

// The distance is y / (depth - x). Only the distance of a pixel is used and never its position.
float4 DeviceToViewSpaceTransformFactors() {
    return float4(-1.1920929e-7, constants.near_distance, 0.0, 0.0);
}

float ViewSpaceToMetersFactor() {
    return 1.0;
}

float JitterSequenceLength() {
    return constants.jitter_count;
}

// The algorithm only compares it with zero.
float FrameIndex() {
    return float(constants.has_history);
}

// Recommended values of AMD.
float VelocityFactor() {
    return 1.0;
}

float AccumulationAddedPerFrame() {
    return 0.333;
}

float MinDisocclusionAccumulation() {
    return -0.333;
}

// The image already contains the exposure.
float Exposure() {
    return 1.0;
}

float SampleLanczos2Weight(float x) {
    return 0.0; // Only for a table that is not used.
}

uint2 clamp_pixel(int2 pixel, uint2 size) {
    return uint2(clamp(pixel, 0, int2(size) - 1));
}

#include "fsr3upscaler/ffx_fsr3upscaler_common.h"
