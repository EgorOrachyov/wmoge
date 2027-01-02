#include "material_gbuffer_vs_ps.generated.hlsl"

#include "cutout.hlsl"
#include "gbuffer.hlsl"
#include "material_vertex.hlsl"

// Cooking replaces this file with the code of a material graph.
#include "engine_material.hlsl"

// Same value as in MaterialValues.
static const uint SPARKLES_PARAMETER = 62;

struct Varyings {
    MaterialVaryings material;
    float4           previous_position : PREVIOUS_POSITION; // Clip space.
};

Varyings gbuffer_vs(uint vertex : SV_VertexID, uint draw : SV_InstanceID) {
    const DrawItem item   = draws[draw];
    const Vertex   corner = get_vertex(item, vertex);

    Varyings output;
    output.material          = make_material_varyings(item, corner);
    output.previous_position = mul(get_view().previous_clip_from_world, float4(corner.previous_position, 1.0));
    return output;
}

GBufferOutput gbuffer_ps(Varyings varyings, bool is_front : SV_IsFrontFace) {
    const MaterialVaryings material = varyings.material;
#if IS_CUTOUT
    if (is_cut_out(material.material, material.uvs.xy)) {
        discard;
    }
#endif

    const View    view    = get_view();
    const Surface surface = get_surface(make_surface_input(material, is_front));
#if SHADING == SHADING_UNLIT
    const float3 luminance = (surface.base_color + surface.emission) * get_light_group_color(material.instance);
#else
    const float3 luminance = surface.emission * get_light_group_color(material.instance);
#endif
    const bool receives_decals = (instances[material.instance].flags & INSTANCE_RECEIVE_DECALS) != 0;
    const bool sparkles        = materials[material.material].parameters[SPARKLES_PARAMETER] > 0.0;

    GBufferOutput output;
    output.color   = float4(surface.base_color, surface.occlusion);
    output.normal  = float4(surface.normal * 0.5 + 0.5, 0.0);
    output.surface = float4(surface.roughness, surface.metallic, surface.specular, surface.custom.x);
    output.motion  = material.position.xy * view.pixel_size - view.jitter - get_uv(varyings.previous_position);
    output.light   = float4(luminance * view.exposure, 0.0);
    output.object  = pack_object(
        material.instance,
        SHADING == SHADING_UNLIT ? SHADING_MODEL_UNLIT : SHADING_MODEL_LIT,
        (receives_decals ? OBJECT_RECEIVES_DECALS : 0) | (sparkles ? OBJECT_SPARKLES : 0),
        surface.custom.y);
    return output;
}
