#include "fsr_clear_cs.generated.hlsl"

[numthreads(8, 8, 1)]
void fsr_clear_cs(uint2 pixel : SV_DispatchThreadID) {
    if (all(pixel < constants.size)) {
        previous_depth[pixel] = 0;
    }

    if (all(pixel < constants.output_size)) {
        locks[pixel] = 0.0;
    }
}
