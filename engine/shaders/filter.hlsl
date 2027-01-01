// Filters for images.
#pragma once

// Catmull-Rom filter, sharper than bilinear. Leaves out the corners, which hardly count.
float4 sample_sharp(Texture2D<float4> image, SamplerState linear_clamp, float2 uv, float2 size) {
    const float2 position = uv * size;
    const float2 center   = floor(position - 0.5) + 0.5;
    const float2 f        = position - center;
    const float2 w0       = f * (-0.5 + f * (1.0 - 0.5 * f));
    const float2 w1       = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2       = f * (0.5 + f * (2.0 - 1.5 * f));
    const float2 w3       = f * f * (-0.5 + 0.5 * f);
    const float2 w12      = w1 + w2;
    const float2 uv0      = (center - 1.0) / size;
    const float2 uv12     = (center + w2 / w12) / size;
    const float2 uv3      = (center + 2.0) / size;
    const float  top      = w12.x * w0.y;
    const float  left     = w0.x * w12.y;
    const float  middle   = w12.x * w12.y;
    const float  right    = w3.x * w12.y;
    const float  bottom   = w12.x * w3.y;

    float4 sum = image.SampleLevel(linear_clamp, float2(uv12.x, uv0.y), 0) * top;
    sum += image.SampleLevel(linear_clamp, float2(uv0.x, uv12.y), 0) * left;
    sum += image.SampleLevel(linear_clamp, uv12, 0) * middle;
    sum += image.SampleLevel(linear_clamp, float2(uv3.x, uv12.y), 0) * right;
    sum += image.SampleLevel(linear_clamp, float2(uv12.x, uv3.y), 0) * bottom;
    return sum / (top + left + middle + right + bottom);
}
