#include "depth_vs_ps.generated.hlsl"

#include "cutout.hlsl"
#include "deformation.hlsl"

float4 depth_vs(uint vertex : SV_VertexID, uint draw : SV_InstanceID) : SV_Position {
    return get_clip_position(get_vertex_position(draws[draw], vertex));
}

struct Varyings {
    float4 position : SV_Position;
    float2 uv : UV;
    nointerpolation uint material : MATERIAL;
};

Varyings depth_cutout_vs(uint vertex : SV_VertexID, uint draw : SV_InstanceID) {
    const DrawItem item = draws[draw];

    Varyings output;
    output.position = get_clip_position(get_vertex_position(item, vertex));
    output.uv       = get_vertex_uv(item, vertex);
    output.material = item.material;
    return output;
}

void depth_cutout_ps(Varyings input) {
    if (is_cut_out(input.material, input.uv)) {
        discard;
    }
}
