#include "shadow_clear_vs_ps.generated.hlsl"

// Triangle that covers the viewport at an infinite distance.
float4 shadow_clear_vs(uint vertex : SV_VertexID) : SV_Position {
    return float4(vertex == 1 ? 3.0 : -1.0, vertex == 2 ? 3.0 : -1.0, 0.0, 1.0);
}
