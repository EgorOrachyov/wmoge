#include "debug_view_cs.generated.hlsl"

#include "color.hlsl"
#include "focus.hlsl"
#include "gbuffer.hlsl"
#include "indirect.hlsl"
#include "lights.hlsl"

// Same values as DebugView.
static const uint VIEW_BASE_COLOR    = 1;
static const uint VIEW_NORMAL        = 2;
static const uint VIEW_ROUGHNESS     = 3;
static const uint VIEW_METALLIC      = 4;
static const uint VIEW_SPECULAR      = 5;
static const uint VIEW_OCCLUSION     = 6;
static const uint VIEW_EMISSION      = 7;
static const uint VIEW_SHADING_MODEL = 8;
static const uint VIEW_INSTANCE      = 9;
static const uint VIEW_DRAW_SET      = 10;
static const uint VIEW_MOTION        = 11;
static const uint VIEW_DEPTH         = 12;
static const uint VIEW_DIRECT        = 13;
static const uint VIEW_INDIRECT      = 14;
static const uint VIEW_CASCADES      = 15;
static const uint VIEW_LIGHT_COUNT   = 16;
static const uint VIEW_FOCUS         = 17;
static const uint VIEW_PROBES        = 18;
static const uint VIEW_CUBEMAPS      = 19;

// Different colors for neighboring numbers.
float3 get_number_color(uint number) {
    const uint hash = (number + 1) * 2654435761;
    return float3((hash >> 24) & 0xFF, (hash >> 16) & 0xFF, (hash >> 8) & 0xFF) / 255.0;
}

// Brightness of a surface that faces the camera, so colors over it keep the shape of the scene.
float get_shape(float3 normal, float3 to_viewer) {
    return 0.3 + 0.7 * saturate(dot(normal, to_viewer));
}

uint count_lights(float2 pixel, float3 position) {
    uint count = 0;
    if (light_info[0].light_count > 0) {
        const uint first_word = get_first_cell_word(get_cell(pixel, position));
        for (uint word = 0; word < CELL_LIGHT_WORDS; ++word) {
            count += countbits(view_cells[first_word + word]);
        }
    }

    return count;
}

// Black for zero, then from blue over green to red for 16.
float3 get_heat_color(uint count) {
    const float heat = saturate(float(count) / 16.0);
    return count == 0 ? 0.0 : saturate(float3(heat * 2.0 - 1.0, 1.0 - abs(heat * 2.0 - 1.0), 1.0 - heat * 2.0));
}

float3 get_view_color(uint2 pixel, float pixel_depth) {
    const View    view      = get_view();
    const uint    object    = gbuffer_object[pixel];
    const float4  normal    = gbuffer_normal[pixel];
    const Surface surface   = unpack_surface(gbuffer_color[pixel], normal, gbuffer_surface[pixel], object);
    const float2  uv        = (float2(pixel) + 0.5) * view.pixel_size;
    const float3  position  = get_world_position(uv, pixel_depth);
    const float3  to_viewer = normalize(view.camera_position - position);
    const bool    is_lit    = get_object_shading(object) != SHADING_MODEL_UNLIT;
    switch (constants.view) {
        case VIEW_BASE_COLOR:
            return linear_to_srgb(surface.base_color);
        case VIEW_NORMAL:
            return normal.xyz;
        case VIEW_ROUGHNESS:
            return surface.roughness;
        case VIEW_METALLIC:
            return surface.metallic;
        case VIEW_SPECULAR:
            return surface.specular;
        case VIEW_OCCLUSION:
            return surface.occlusion;
        case VIEW_EMISSION:
            return linear_to_srgb(gbuffer_light[pixel].rgb);
        case VIEW_SHADING_MODEL:
            return get_number_color(get_object_shading(object));
        case VIEW_INSTANCE:
            return get_number_color(get_object_instance(object));
        case VIEW_DRAW_SET:
            return get_number_color(instances[get_object_instance(object)].draw_set);
        case VIEW_MOTION:
            // Gray stands still. Full red or green means eight pixels.
            return float3(0.5 + gbuffer_motion[pixel].xy * view.resolution / 16.0, 0.5);
        case VIEW_DEPTH:
            return linear_to_srgb((view.near_distance / pixel_depth / constants.depth_range).xxx);
        case VIEW_DIRECT:
            return is_lit ? linear_to_srgb(
                                light_directly(surface, make_surface_brdf(surface), to_viewer, position, float2(pixel) + 0.5) * view.exposure)
                          : 0.0;
        case VIEW_INDIRECT:
            return is_lit ? linear_to_srgb(
                                light_indirectly(surface, make_surface_brdf(surface), to_viewer, position, float2(pixel) + 0.5) * view.exposure)
                          : 0.0;
        case VIEW_CASCADES: {
            float3     place;
            const uint cascade = find_cascade(position, place);
            const bool is_used = cascade < light_info[0].cascade_count;
            return (is_used ? get_number_color(cascade) : 1.0) * get_shape(surface.normal, to_viewer);
        }
        case VIEW_LIGHT_COUNT:
            return get_heat_color(count_lights(float2(pixel) + 0.5, position)) * get_shape(surface.normal, to_viewer);
        case VIEW_FOCUS: {
            // The strongest color means two percent of the image height.
            const float  radius = get_blur_radius(pixel_depth, constants.focus_strength, constants.focus_depth);
            const float3 color  = radius > 0.0 ? float3(0.1, 0.3, 1.0) : float3(1.0, 0.2, 0.1);
            return lerp(1.0, color, saturate(abs(radius) / 0.02)) * get_shape(surface.normal, to_viewer);
        }
        case VIEW_PROBES: {
            const ProbeLight light =
                get_probe_light(position, surface.normal, get_cell(float2(pixel) + 0.5, position));
            return linear_to_srgb(get_diffuse_light(light, surface.normal) * view.exposure);
        }
        case VIEW_CUBEMAPS: {
            // As if everything was a perfect mirror.
            const uint3      cell  = get_cell(float2(pixel) + 0.5, position);
            const ProbeLight light = get_probe_light(position, surface.normal, cell);
            return linear_to_srgb(
                get_mirrored_light(light, position, surface.normal, to_viewer, 0.0, cell) * view.exposure);
        }
        default:
            return 0.0;
    }
}

[numthreads(8, 8, 1)]
void debug_view_cs(uint2 pixel : SV_DispatchThreadID) {
    if (all(pixel < uint2(get_view().resolution))) {
        const float pixel_depth = depth[pixel];
        output[pixel]           = float4(pixel_depth > 0.0 ? get_view_color(pixel, pixel_depth) : 0.0, 1.0);
    }
}
