// Vertex shader of all passes that run materials. Include it after the declaration of `draws`.
#pragma once

#include "deformation.hlsl"
#include "surface.hlsl"

struct MaterialVaryings {
    float4 position : SV_Position;
    float3 world_position : WORLD_POSITION;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
    float4 uvs : UV;
    float4 color : COLOR;
    nointerpolation uint instance : INSTANCE;
    nointerpolation uint material : MATERIAL;
};

MaterialVaryings make_material_varyings(DrawItem item, Vertex corner) {
    MaterialVaryings output;
    output.position       = get_clip_position(corner.position);
    output.world_position = corner.position;
    output.normal         = corner.normal;
    output.tangent        = corner.tangent;
    output.uvs            = float4(corner.uv, corner.uv2);
    output.color          = corner.color;
    output.instance       = item.instance;
    output.material       = item.material;
    return output;
}

MaterialVaryings material_vs(uint vertex : SV_VertexID, uint draw : SV_InstanceID) {
    const DrawItem item = draws[draw];
    return make_material_varyings(item, get_vertex(item, vertex));
}

SurfaceInput make_surface_input(MaterialVaryings varyings, bool is_front) {
    const Instance instance = instances[varyings.instance];
    const float    side     = is_front != is_mirrored(instance) ? 1.0 : -1.0;

    SurfaceInput input;
    input.material       = varyings.material;
    input.uv             = varyings.uvs.xy;
    input.uv2            = varyings.uvs.zw;
    input.color          = varyings.color;
    input.position       = varyings.world_position;
    input.normal         = normalize(varyings.normal) * side;
    input.tangent        = float4(normalize(varyings.tangent.xyz), varyings.tangent.w);
    input.custom         = instance.custom;
    input.time           = get_view().time;
    input.particle_color = 1.0;
    input.particle_age   = 0.0;
    return input;
}
