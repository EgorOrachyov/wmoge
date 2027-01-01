// Packing of a surface into the textures of the G-buffer.
#pragma once

#include "surface.hlsl"

// Same values as ShadingModel.
static const uint SHADING_MODEL_LIT   = 0;
static const uint SHADING_MODEL_UNLIT = 1;

static const uint OBJECT_INSTANCE_MASK   = (1 << 17) - 1;
static const uint OBJECT_SHADING_SHIFT   = 17;
static const uint OBJECT_RECEIVES_DECALS = 1 << 21;
static const uint OBJECT_SPARKLES        = 1 << 22;

struct GBufferOutput {
    float4 color : SV_Target0;   // Base color, occlusion.
    float4 normal : SV_Target1;  // World space.
    float4 surface : SV_Target2; // Roughness, metallic, specular, custom 1.
    float2 motion : SV_Target3;  // From the previous to the current image, in parts of its size.
    float4 light : SV_Target4;   // Emission with exposure.
    uint   object : SV_Target5;  // Instance, shading model, flags, custom 2.
};

uint pack_object(uint instance, uint shading, uint flags, float custom) {
    return instance | (shading << OBJECT_SHADING_SHIFT) | flags | (uint(round(saturate(custom) * 255.0)) << 24);
}

uint get_object_instance(uint object) {
    return object & OBJECT_INSTANCE_MASK;
}

uint get_object_shading(uint object) {
    return (object >> OBJECT_SHADING_SHIFT) & 0xF;
}

Surface unpack_surface(float4 color, float4 normal, float4 surface, uint object) {
    Surface result;
    result.base_color = color.rgb;
    result.roughness  = surface.x;
    result.normal     = normalize(normal.xyz * 2.0 - 1.0);
    result.metallic   = surface.y;
    result.emission   = 0.0;
    result.specular   = surface.z;
    result.occlusion  = color.a;
    result.opacity    = 1.0;
    result.custom     = float2(surface.w, float(object >> 24) / 255.0);
    return result;
}
