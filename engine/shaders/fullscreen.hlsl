// Vertex shader of passes that cover the whole target. Draw three vertices without an index buffer.
#pragma once

// The triangle winds counterclockwise and lies on the far plane.
float4 fullscreen_vs(uint vertex : SV_VertexID) : SV_Position {
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    return float4(corner * 2.0f - 1.0f, 0.0f, 1.0f);
}
