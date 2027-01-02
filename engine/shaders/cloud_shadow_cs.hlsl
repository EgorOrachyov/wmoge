#include "cloud_shadow_cs.generated.hlsl"

#include "clouds.hlsl"
#include "scene.hlsl"

static const uint STEPS = 12;

[numthreads(8, 8, 1)]
void cloud_shadow_cs(uint2 pixel : SV_DispatchThreadID) {
    uint2 size;
    output.GetDimensions(size.x, size.y);
    const View      view   = get_view();
    const CloudInfo info   = cloud_info[0];
    const float     width  = 1.0 / view.cloud_shadow_scale;
    const float2    slope  = view.sun_direction.xz / max(view.sun_direction.y, 0.05);
    const float2    center = view.camera_position.xz + slope * max(info.base_height - view.camera_position.y, 0.0);
    float2          place  = (float2(pixel) + 0.5) / float2(size) * width;
    place += round((center - place) / width) * width;

    const float step = info.thickness / float(STEPS);
    float       sum  = 0.0;
    for (uint i = 0; i < STEPS; ++i) {
        const float height = (float(i) + 0.5) / float(STEPS);
        sum += get_cloud_density(info, place + slope * (height * info.thickness), height, false);
    }

    output[pixel] = exp(-sum * step * length(float3(slope.x, 1.0, slope.y)));
}
