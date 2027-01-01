#include "decals_vs_ps.generated.hlsl"

#include "bindless.hlsl"
#include "gbuffer.hlsl"

static const uint NO_TARGET = 0xFFFFFFFF;

static const uint DECAL_HAS_NORMAL  = 1 << 0;
static const uint DECAL_HAS_MASK    = 1 << 1;
static const uint DECAL_IS_MIRRORED = 1 << 2;

struct DecalVaryings {
    float4               position : SV_Position;
    nointerpolation uint decal : DECAL;
};

struct DecalOutput {
    float4 color : SV_Target0;
    float4 normal : SV_Target1;
    float4 surface : SV_Target2;
    float4 light : SV_Target3;
};

// Only the back of the cube is drawn, so the camera can be inside.
DecalVaryings decal_vs(uint vertex : SV_VertexID, uint index : SV_InstanceID) {
    static const uint CORNERS[6] = {0, 1, 2, 2, 1, 3};

    const GpuDecal decal       = decals[index];
    const uint     corner      = CORNERS[vertex % 6];
    const uint     axis        = vertex / 6 % 3;
    const bool     is_negative = vertex >= 18;
    const bool     is_mirrored = (decal.flags & DECAL_IS_MIRRORED) != 0;
    const float    u           = float(corner & 1) - 0.5;
    float3         place;
    place[axis]           = is_negative ? -0.5 : 0.5;
    place[(axis + 1) % 3] = is_negative != is_mirrored ? -u : u;
    place[(axis + 2) % 3] = float(corner >> 1) - 0.5;

    DecalVaryings output;
    output.position = mul(get_view().clip_from_world, float4(mul(decal.world_from_decal, float4(place, 1.0)), 1.0));
    output.decal    = index;
    return output;
}

float3 get_pixel_position(int2 pixel, float pixel_depth) {
    return get_world_position((float2(pixel) + 0.5) * get_view().pixel_size, pixel_depth);
}

// Change of the position to the next pixel. The closer neighbor is probably part of the same surface.
float3 get_slope(int2 pixel, int2 step, float pixel_depth, float3 position) {
    const float after  = depth[pixel + step];
    const float before = depth[pixel - step];
    if (abs(after - pixel_depth) < abs(before - pixel_depth)) {
        return get_pixel_position(pixel + step, after) - position;
    }

    return before > 0.0 ? position - get_pixel_position(pixel - step, before) : 0.0;
}

float4 sample_decal(uint texture, float2 uv, float2 uv_dx, float2 uv_dy) {
    return sample_texture_grad(texture & 0xFFFF, texture >> 16, uv, uv_dx, uv_dy);
}

DecalOutput decal_ps(DecalVaryings varyings) {
    const int2     pixel       = int2(varyings.position.xy);
    const GpuDecal decal       = decals[varyings.decal];
    const uint     object      = gbuffer_object[pixel];
    const float    pixel_depth = depth[pixel];
    const bool     is_target   = decal.target == NO_TARGET ? (object & OBJECT_RECEIVES_DECALS) != 0
                                                           : get_object_instance(object) == decal.target;
    if (!is_target || pixel_depth == 0.0) {
        discard;
    }

    const float3 position = get_pixel_position(pixel, pixel_depth);
    const float3 place    = mul(decal.decal_from_world, float4(position, 1.0));
    if (any(abs(place) > 0.5)) {
        discard;
    }

    // Normal maps would make the angle noisy, so the shape of the surface comes from its depth.
    const float3 right  = get_slope(pixel, int2(1, 0), pixel_depth, position);
    const float3 down   = get_slope(pixel, int2(0, 1), pixel_depth, position);
    const float3 across = cross(down, right);
    const float3 x_axis = mul((float3x3)decal.world_from_decal, float3(1.0, 0.0, 0.0));
    const float3 y_axis = mul((float3x3)decal.world_from_decal, float3(0.0, 1.0, 0.0));
    const float3 z_axis = normalize(mul((float3x3)decal.world_from_decal, float3(0.0, 0.0, 1.0)));
    const float3 normal = dot(across, across) > 0.0 ? normalize(across) : z_axis;
    const float  fade   = smoothstep(decal.fade_cosine, lerp(decal.fade_cosine, 1.0, 0.25), dot(normal, z_axis));

    const float2 scale = float2(1.0, -1.0) * exp2(get_view().mip_bias);
    const float2 uv    = place.xy * float2(1.0, -1.0) + 0.5;
    const float2 uv_dx = mul((float3x3)decal.decal_from_world, right).xy * scale;
    const float2 uv_dy = mul((float3x3)decal.decal_from_world, down).xy * scale;
    const float4 color = sample_decal(decal.color, uv, uv_dx, uv_dy) * decal.tint;
    const float  alpha = color.a * fade;
    if (alpha <= 0.0) {
        discard;
    }

    DecalOutput output;
    output.color   = float4(color.rgb, alpha);
    output.normal  = 0.0;
    output.surface = 0.0;
    output.light   = float4(color.rgb * decal.emission * alpha * get_view().exposure, 0.0);
    if ((decal.flags & DECAL_HAS_NORMAL) != 0) {
        const float2 bend      = sample_decal(decal.normal, uv, uv_dx, uv_dy).xy * 2.0 - 1.0;
        const float3 tangent   = normalize(x_axis - normal * dot(x_axis, normal));
        const float3 bitangent = normalize(y_axis - normal * dot(y_axis, normal));
        const float3 bent =
            normalize(tangent * bend.x + bitangent * bend.y + normal * sqrt(saturate(1.0 - dot(bend, bend))));
        output.normal = float4(bent * 0.5 + 0.5, alpha);
    }

    if ((decal.flags & DECAL_HAS_MASK) != 0) {
        output.surface = float4(sample_decal(decal.mask, uv, uv_dx, uv_dy).gb, 0.0, alpha);
    }

    return output;
}
