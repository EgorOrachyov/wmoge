#include "reflections_combine_cs.generated.hlsl"

#include "gbuffer.hlsl"
#include "indirect.hlsl"

float get_distance(uint2 pixel) {
    return get_view().near_distance / max(depth[pixel], 1e-9);
}

// Enlarge the reflections along the edges of surfaces.
float4 get_image_reflection(uint2 pixel, float3 normal) {
    uint2 size;
    reflections.GetDimensions(size.x, size.y);
    if (all(size == 1)) {
        return 0.0; // Off.
    }

    const uint2  base     = pixel / 2;
    const float2 fraction = float2(pixel % 2) * 0.5;
    const float  distance = get_distance(pixel);
    float4       sum      = 0.0;
    float        weights  = 0.0;
    for (uint i = 0; i < 4; ++i) {
        const uint2  offset   = uint2(i & 1, i >> 1);
        const uint2  neighbor = min(base + offset, size - 1);
        const uint2  place    = min(neighbor * 2, uint2(get_view().resolution) - 1);
        const float2 linears  = lerp(1.0 - fraction, fraction, float2(offset));
        const float  edge     = saturate(1.0 - abs(get_distance(place) - distance) / (distance * 0.03));
        const float  facing   = pow(saturate(dot(normalize(gbuffer_normal[place].xyz * 2.0 - 1.0), normal)), 32.0);
        const float  weight   = linears.x * linears.y * (edge * facing + 1e-4);
        sum += reflections[neighbor] * weight;
        weights += weight;
    }

    return sum / max(weights, 1e-6);
}

[numthreads(8, 8, 1)]
void reflections_combine_cs(uint2 pixel : SV_DispatchThreadID) {
    const View view = get_view();
    if (any(pixel >= uint2(view.resolution))) {
        return;
    }

    float3      result      = light[pixel].rgb;
    const float pixel_depth = depth[pixel];
    const uint  object      = gbuffer_object[pixel];
    if (pixel_depth > 0.0 && get_object_shading(object) != SHADING_MODEL_UNLIT) {
        Surface surface = unpack_surface(gbuffer_color[pixel], gbuffer_normal[pixel], gbuffer_surface[pixel], object);
        const float2 uv        = (float2(pixel) + 0.5) * view.pixel_size;
        surface.occlusion      = min(surface.occlusion, ambient_occlusion.SampleLevel(linear_clamp, uv, 0));
        const float3     position  = get_world_position(uv, pixel_depth);
        const float3     to_viewer = normalize(view.camera_position - position);
        const Brdf       brdf      = make_brdf(surface.base_color, surface.metallic, surface.specular, surface.roughness);
        const uint3      cell      = get_cell(float2(pixel) + 0.5, position);
        const ProbeLight probes    = get_probe_light(position, surface.normal, cell);
        const float3 mirrored = mirror_indirectly(surface, brdf, to_viewer, probes, position, cell) * view.exposure;

        // The image already contains the exposure, and its light is not blocked by the corner it lies in.
        const float4 image  = get_image_reflection(pixel, surface.normal);
        const float3 mirror = get_environment_reflectance(
            brdf.specular, surface.roughness, saturate(dot(surface.normal, to_viewer)));
        result += mirrored * (1.0 - image.a) + mirror * image.rgb;
    }

    output[pixel] = float4(result, 1.0);
}
