#include "shadow_vs_ps.generated.hlsl"

#include "cutout.hlsl"
#include "deformation.hlsl"

float4 get_shadow_position(DrawItem item, uint vertex) {
    return mul(shadow_views[constants.view], float4(get_vertex_position(item, vertex), 1.0));
}

float4 shadow_vs(uint vertex : SV_VertexID, uint draw : SV_InstanceID) : SV_Position {
    return get_shadow_position(draws[draw], vertex);
}

struct Varyings {
    float4 position : SV_Position;
    float2 uv : UV;
    nointerpolation uint material : MATERIAL;
};

Varyings shadow_cutout_vs(uint vertex : SV_VertexID, uint draw : SV_InstanceID) {
    const DrawItem item = draws[draw];

    Varyings output;
    output.position = get_shadow_position(item, vertex);
    output.uv       = get_vertex_uv(item, vertex);
    output.material = item.material;
    return output;
}

void shadow_cutout_ps(Varyings input) {
    if (is_cut_out(input.material, input.uv)) {
        discard;
    }
}
