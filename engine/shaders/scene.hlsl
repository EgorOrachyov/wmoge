// Access to the common binding set.
#pragma once

#include "scene.generated.hlsl"

static const uint INSTANCE_VISIBLE        = 1 << 0;
static const uint INSTANCE_CAST_SHADOW    = 1 << 1;
static const uint INSTANCE_STATIC         = 1 << 2;
static const uint INSTANCE_RECEIVE_DECALS = 1 << 3;
static const uint INSTANCE_MIRRORED       = 1 << 16; // Its scale is negative, so triangles wind the other way.

static const uint LIGHT_SPOT        = 1 << 0;
static const uint LIGHT_HAS_SHADOW  = 1 << 1;
static const uint LIGHT_HAS_PATTERN = 1 << 2;

static const uint FOG_IS_SPHERE = 1 << 0;
static const uint FOG_REMOVES   = 1 << 1;

static const uint VERTEX_FORMAT_STATIC_COLOR_UV2 = 1;

View get_view() {
    return views[0];
}

// Position of a pixel from its depth. The image coordinate grows to the right and down.
float3 get_world_position(float2 uv, float depth) {
    const float4 clip     = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    const float4 position = mul(get_view().world_from_clip, clip);
    return position.xyz / position.w;
}

// Way from the camera to a distance of one meter along the view.
float3 get_view_ray(float2 uv) {
    const View view = get_view();
    return get_world_position(uv, view.near_distance) - view.camera_position;
}

// Image coordinate of a position in clip space.
float2 get_uv(float4 clip) {
    return float2(0.5, 0.5) + float2(0.5, -0.5) * clip.xy / clip.w;
}

// Same values as Deformation.
static const uint DEFORMATION_STATIC = 0;

uint get_deformation(Instance instance) {
    return (instance.flags >> 8) & 0xF;
}

bool is_mirrored(Instance instance) {
    return (instance.flags & INSTANCE_MIRRORED) != 0;
}

uint get_vertex_format(Instance instance) {
    return (instance.flags >> 12) & 0xF;
}

// Current color and brightness of the lamps to which an object belongs.
float3 get_light_group_color(uint instance) {
    return views[0].light_groups[(instances[instance].flags >> 17) & 7].rgb;
}
