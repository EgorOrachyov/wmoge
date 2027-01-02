// Tests of bounds against a view. Include it after the generated file.
#pragma once

#include "scene.hlsl"

static const uint GROUP_TRANSPARENT = 1 << 0;
static const uint GROUP_CUTOUT      = 1 << 1;
static const uint GROUP_TWO_SIDED   = 1 << 2;
static const uint GROUP_MIRRORED    = 1 << 3; // Only if it is one-sided.

// Shadows can contain only a part of the objects. Also in visibility_pass_internal.hpp.
static const uint VIEW_ONLY_STATIC = 1 << 0;
static const uint VIEW_ONLY_MOVING = 1 << 1;

// Same order as VisibilityCounter. All but the items and entries count only the camera.
static const uint COUNTER_VISIBLE   = 0;
static const uint COUNTER_HIDDEN    = 1;
static const uint COUNTER_ITEMS     = 2;
static const uint COUNTER_SKIPPED   = 3;
static const uint COUNTER_COMMANDS  = 4;
static const uint COUNTER_TRIANGLES = 5;
static const uint COUNTER_ENTRIES   = 6;

// World bounds of an instance: center and radius.
float4 get_world_sphere(Instance instance, MeshEntry mesh) {
    const float3x4 transform = instance.world_from_local;
    const float3   x         = float3(transform[0].x, transform[1].x, transform[2].x);
    const float3   y         = float3(transform[0].y, transform[1].y, transform[2].y);
    const float3   z         = float3(transform[0].z, transform[1].z, transform[2].z);
    // This limit of the largest scale is also safe for sheared transforms.
    const float scale = sqrt(max(
        dot(x, x) + abs(dot(x, y)) + abs(dot(x, z)),
        max(dot(y, y) + abs(dot(x, y)) + abs(dot(y, z)), dot(z, z) + abs(dot(x, z)) + abs(dot(y, z)))));
    return float4(mul(transform, float4(mesh.center, 1.0)), mesh.radius * scale);
}

bool is_in_view(CullView view, float4 sphere) {
    for (uint i = 0; i < 6; ++i) {
        if (dot(view.planes[i].xyz, sphere.xyz) + view.planes[i].w < -sphere.w) {
            return false;
        }
    }

    return true;
}

// Radius on screen as a part of the image height.
float get_screen_size(CullView view, float4 sphere) {
    return sphere.w * view.size_scale / max(distance(sphere.xyz, view.position), 1e-3);
}

// Return lod_count if nothing is loaded yet.
uint select_lod(MeshEntry mesh, float screen_size) {
    uint lod = 0;
    while (lod + 1 < mesh.lod_count && screen_size < mesh.screen_sizes[lod + 1]) {
        ++lod;
    }

    return max(lod, mesh.first_loaded_lod);
}

// Smallest and largest x / depth of a sphere in front of the camera.
float2 get_slopes(float center, float depth, float radius) {
    const float tangent = sqrt(max(center * center + depth * depth - radius * radius, 0.0));
    return float2(
        (tangent * center - radius * depth) / (tangent * depth + radius * center),
        (tangent * center + radius * depth) / (tangent * depth - radius * center));
}

// Whether the depth pyramid shows something nearer everywhere in front of a sphere. Depth is reversed.
bool is_hidden(CullView view, float4 sphere, Texture2D<float2> pyramid) {
    const float3 center = mul(view.view_from_world, float4(sphere.xyz, 1.0));
    const float  depth  = -center.z;
    if (depth - sphere.w <= view.near_distance) {
        return false;
    }

    const float2 x     = get_slopes(center.x, depth, sphere.w) * view.projection.x;
    const float2 y     = get_slopes(center.y, depth, sphere.w) * view.projection.y;
    const float2 first = float2(x.x, -y.y) * 0.5 + 0.5;
    const float2 last  = float2(x.y, -y.x) * 0.5 + 0.5;
    const uint2  begin = uint2(clamp(first * view.resolution, 0.0, view.resolution - 1.0));
    const uint2  end   = uint2(clamp(last * view.resolution, 0.0, view.resolution - 1.0));

    // A texel of mip zero covers two pixels. Choose the mip in which the bounds cover at most two texels each way.
    uint width, height, mip_count;
    pyramid.GetDimensions(0, width, height, mip_count);
    const uint2 extent = end - begin;
    const uint  mip    = min(firstbithigh(max(max(extent.x, extent.y), 1)), mip_count - 1);
    const uint2 low    = begin >> (mip + 1);
    const uint2 high   = end >> (mip + 1);
    float       farthest = 1.0;
    for (uint row = low.y; row <= high.y; ++row) {
        for (uint column = low.x; column <= high.x; ++column) {
            farthest = min(farthest, pyramid.Load(uint3(column, row, mip)).x);
        }
    }

    return view.near_distance / (depth - sphere.w) < farthest;
}
