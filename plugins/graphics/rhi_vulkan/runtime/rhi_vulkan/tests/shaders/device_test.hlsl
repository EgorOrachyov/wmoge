// Shaders of the device tests. Compile every entry point after a change, for example:
// dxc -spirv -fspv-target-env=vulkan1.3 -fvk-use-scalar-layout -O3 -T cs_6_0 -E multiply_main -Vn MULTIPLY_SHADER
//     -Fh multiply.generated.hpp device_test.hlsl

[[vk::binding(0, 0)]] Texture2D<float4> g_textures[];
[[vk::binding(1, 0)]] SamplerState g_samplers[];

struct Constants {
    float4 color;
    float  depth;
    uint   factor;
    uint   texture_index;
    uint   sampler_index;
};

[[vk::push_constant]] Constants g_constants;

[[vk::binding(0, 1)]] StructuredBuffer<uint> g_input;
[[vk::binding(1, 1)]] RWStructuredBuffer<uint> g_output;

[numthreads(16, 1, 1)]
void multiply_main(uint3 id : SV_DispatchThreadID) {
    g_output[id.x] = g_input[id.x] * g_constants.factor;
}

[[vk::image_format("rgba8")]] [[vk::binding(0, 2)]] RWTexture2D<float4> g_target;

[numthreads(4, 4, 1)]
void sample_main(uint3 id : SV_DispatchThreadID) {
    const float2 uv = (float2(id.xy) + 0.5) / 4.0;
    g_target[id.xy] =
        g_textures[NonUniformResourceIndex(g_constants.texture_index)].SampleLevel(
            g_samplers[NonUniformResourceIndex(g_constants.sampler_index)], uv, 0
        );
}

// Covers the upper left half of the target with a counterclockwise triangle.
float4 vertex_main(uint vertex : SV_VertexID) : SV_Position {
    const float2 positions[3] = {float2(-1.0, 1.0), float2(-1.0, -1.0), float2(1.0, 1.0)};
    return float4(positions[vertex % 3], g_constants.depth, 1.0);
}

float4 pixel_main() : SV_Target {
    return g_constants.color;
}
