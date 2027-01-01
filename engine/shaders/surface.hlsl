// Interface between material graphs and the passes of the engine.
#pragma once

#include "bindless.hlsl"
#include "deformation.hlsl"

struct Surface {
    float3 base_color;
    float  roughness;
    float3 normal; // World space.
    float  metallic;
    float3 emission; // Nits.
    float  specular;
    float  occlusion;
    float  opacity;
    float2 custom; // The meaning depends on the shading model.
};

struct SurfaceInput {
    uint   material; // Index in materials.
    float2 uv;
    float2 uv2;
    float4 color;
    float3 position; // World space.
    float3 normal;   // Faces the viewer.
    float4 tangent;
    float4 custom; // Value of the instance.
    float  time;
    float4 particle_color; // White for meshes.
    float  particle_age;   // Zero for meshes.
};

Surface make_surface(SurfaceInput input) {
    Surface surface;
    surface.base_color = 1.0;
    surface.roughness  = 0.5;
    surface.normal     = input.normal;
    surface.metallic   = 0.0;
    surface.emission   = 0.0;
    surface.specular   = 0.5;
    surface.occlusion  = 1.0;
    surface.opacity    = 1.0;
    surface.custom     = 0.0;
    return surface;
}

float get_material_parameter(SurfaceInput input, uint index) {
    return materials[input.material].parameters[index];
}

float2 get_material_parameter2(SurfaceInput input, uint index) {
    return float2(materials[input.material].parameters[index], materials[input.material].parameters[index + 1]);
}

float3 get_material_parameter3(SurfaceInput input, uint index) {
    return float3(
        materials[input.material].parameters[index],
        materials[input.material].parameters[index + 1],
        materials[input.material].parameters[index + 2]);
}

float4 get_material_parameter4(SurfaceInput input, uint index) {
    return float4(get_material_parameter3(input, index), materials[input.material].parameters[index + 3]);
}

float4 sample_material_texture(SurfaceInput input, uint slot, float2 uv) {
    const uint texture = materials[input.material].textures[slot];
    return sample_texture(texture & 0xFFFF, texture >> 16, uv, get_view().mip_bias);
}

// Turn the two channels of a normal map into a world space normal.
float3 apply_normal_map(SurfaceInput input, float2 value, float strength) {
    const float2 xy        = (value * 2.0 - 1.0) * strength;
    const float  z         = sqrt(saturate(1.0 - dot(xy, xy)));
    const float3 bitangent = cross(input.normal, input.tangent.xyz) * input.tangent.w;
    return normalize(input.tangent.xyz * xy.x + bitangent * xy.y + input.normal * z);
}
