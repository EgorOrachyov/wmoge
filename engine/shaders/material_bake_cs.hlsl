#include "material_bake_cs.generated.hlsl"

// Color in the left half, emission in nits in the right half. Alpha is zero where the material has a hole.
[numthreads(8, 8, 1)]
void material_bake_cs(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= constants.size)) {
        return;
    }

    const float covered = depth[pixel] > 0.0 ? 1.0 : 0.0;
    output[pixel]       = float4(gbuffer_color[pixel].rgb * covered, covered);
    output[pixel + uint2(constants.size.x, 0)] =
        float4(gbuffer_light[pixel].rgb * covered * constants.emission_scale, covered);
}
