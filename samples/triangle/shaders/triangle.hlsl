#include "triangle.generated.hlsl"

struct Varyings {
    float4 position : SV_Position;
    float3 color : COLOR;
};

Varyings vertex_main(uint vertex : SV_VertexID) {
    const float2 positions[3] = {float2(0.0, 0.6), float2(-0.6, -0.5), float2(0.6, -0.5)};
    const float3 colors[3]    = {float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0)};

    Varyings output;
    output.position = float4(positions[vertex].x / constants.aspect_ratio, positions[vertex].y, 0.0, 1.0);
    output.color    = colors[vertex];
    return output;
}

float4 pixel_main(Varyings input) : SV_Target {
    return float4(input.color, 1.0);
}
