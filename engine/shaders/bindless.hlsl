// Global tables of the device. Take the indices from Device::get_shader_index. Index zero selects a fallback.
#pragma once

[[vk::binding(0, 0)]] Texture2D<float4> g_textures[];
[[vk::binding(1, 0)]] SamplerState g_samplers[];

float4 sample_texture(uint texture_index, uint sampler_index, float2 uv, float mip_bias) {
    return g_textures[NonUniformResourceIndex(texture_index)].SampleBias(
        g_samplers[NonUniformResourceIndex(sampler_index)], uv, mip_bias);
}

// Compute shaders have no derivatives and select the mip themselves.
float4 sample_texture_level(uint texture_index, uint sampler_index, float2 uv, float mip) {
    return g_textures[NonUniformResourceIndex(texture_index)].SampleLevel(
        g_samplers[NonUniformResourceIndex(sampler_index)], uv, mip);
}

float4 sample_texture_grad(uint texture_index, uint sampler_index, float2 uv, float2 uv_dx, float2 uv_dy) {
    return g_textures[NonUniformResourceIndex(texture_index)].SampleGrad(
        g_samplers[NonUniformResourceIndex(sampler_index)], uv, uv_dx, uv_dy);
}

float4 load_texture(uint texture_index, uint2 position, uint mip) {
    return g_textures[NonUniformResourceIndex(texture_index)].Load(int3(position, mip));
}
