#include "upscaler_inputs_cs.generated.hlsl"

#include "motion.hlsl"

[numthreads(8, 8, 1)]
void upscaler_inputs_cs(uint2 pixel : SV_DispatchThreadID) {
    const View view = get_view();
    if (all(pixel == 0)) {
        exposure_change[0] = view.exposure / view.previous_exposure;
    }

    if (all(pixel < uint2(view.resolution))) {
        motion[pixel] = -get_pixel_motion(pixel, depth[pixel], gbuffer_motion[pixel].xy);
    }
}
