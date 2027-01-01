#include "debug_geometry_vs_ps.generated.hlsl"

#include "deformation.hlsl"

float4 debug_geometry_vs(uint vertex : SV_VertexID, uint draw : SV_InstanceID) : SV_Position {
    return get_clip_position(get_vertex_position(draws[draw], vertex));
}

// The colors add up from dark red over yellow to white.
float4 overdraw_ps() : SV_Target {
    return float4(0.2, 0.06, 0.02, 1.0);
}

float4 wireframe_ps() : SV_Target {
    return float4(0.7, 0.9, 0.7, 1.0);
}
