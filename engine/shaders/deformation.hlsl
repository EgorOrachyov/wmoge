// The only place that calculates vertex positions. All passes include it, so their depth always matches.
#pragma once

#include "packing.hlsl"
#include "scene.hlsl"

struct Vertex {
    float3 position; // World space.
    float3 previous_position;
    float3 normal;
    float4 tangent; // The bitangent is cross(normal, tangent.xyz) * tangent.w.
    float2 uv;
    float2 uv2;
    float4 color;
};

float3 load_local_position(DrawItem item, uint vertex_id) {
    return asfloat(positions.Load3((item.first_vertex + vertex_id) * 12));
}

float3 get_vertex_position(DrawItem item, uint vertex_id) {
    const float4 position = float4(load_local_position(item, vertex_id), 1.0);
    precise float3 result = mul(instances[item.instance].world_from_local, position);
    return result;
}

// Passes compare their depth for equality, so this calculation must never be optimized differently.
float4 get_clip_position(float3 position) {
    precise float4 result = mul(get_view().clip_from_world, float4(position, 1.0));
    return result;
}

// Transform a normal with the matrix of cofactors, which also works with scale. The result has no unit length.
float3 transform_normal(float3x4 transform, float3 normal) {
    const float3   x      = transform[0].xyz;
    const float3   y      = transform[1].xyz;
    const float3   z      = transform[2].xyz;
    const float3x3 matrix_of_cofactors = float3x3(cross(y, z), cross(z, x), cross(x, y));
    const float3   result = mul(matrix_of_cofactors, normal);
    return dot(x, cross(y, z)) < 0.0 ? -result : result;
}

uint get_attribute_address(Instance instance, DrawItem item, uint vertex_id) {
    const uint stride = get_vertex_format(instance) == VERTEX_FORMAT_STATIC_COLOR_UV2 ? 28 : 16;
    return item.first_attribute + vertex_id * stride;
}

float2 get_vertex_uv(DrawItem item, uint vertex_id) {
    return asfloat(attributes.Load2(get_attribute_address(instances[item.instance], item, vertex_id) + 8));
}

Vertex get_vertex(DrawItem item, uint vertex_id) {
    const Instance instance = instances[item.instance];
    const float4   position = float4(load_local_position(item, vertex_id), 1.0);
    const uint     address  = get_attribute_address(instance, item, vertex_id);
    const uint4    packed   = attributes.Load4(address);
    const float4   tangent  = unpack_tangent(packed.y);

    Vertex result;
    result.position          = get_vertex_position(item, vertex_id);
    result.previous_position = instance.moved_frame == get_view().frame
                                   ? mul(instance.previous_world_from_local, position)
                                   : result.position;
    result.normal  = normalize(transform_normal(instance.world_from_local, unpack_normal(packed.x)));
    result.tangent = float4(
        normalize(mul((float3x3)instance.world_from_local, tangent.xyz)),
        is_mirrored(instance) ? -tangent.w : tangent.w);
    result.uv      = asfloat(packed.zw);
    result.uv2     = result.uv;
    result.color   = 1.0;
    if (get_vertex_format(instance) == VERTEX_FORMAT_STATIC_COLOR_UV2) {
        const uint3 extra = attributes.Load3(address + 16);
        result.color      = unpack_unorm4(extra.x);
        result.uv2        = asfloat(extra.yz);
    }

    return result;
}
