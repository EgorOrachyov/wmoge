// Conversion between vectors and compact numbers.
#pragma once

float2 octahedral_wrap(float2 value) {
    const float2 sign_of = lerp(-1.0, 1.0, step(0.0, value));
    return (1.0 - abs(value.yx)) * sign_of;
}

// Map a unit vector to the square from -1 to 1.
float2 encode_octahedral(float3 normal) {
    const float2 flat = normal.xy / (abs(normal.x) + abs(normal.y) + abs(normal.z));
    return normal.z >= 0.0 ? flat : octahedral_wrap(flat);
}

float3 decode_octahedral(float2 value) {
    const float z = 1.0 - abs(value.x) - abs(value.y);
    return normalize(float3(z >= 0.0 ? value : octahedral_wrap(value), z));
}

float2 unpack_snorm2(uint value) {
    const int2 bits = int2(int(value << 16) >> 16, int(value) >> 16);
    return max(float2(bits) / 32767.0, -1.0);
}

float4 unpack_unorm4(uint value) {
    return float4((value.xxxx >> uint4(0, 8, 16, 24)) & 0xFF) / 255.0;
}

float3 unpack_normal(uint value) {
    return decode_octahedral(unpack_snorm2(value));
}

// The lowest bit stores the direction of the bitangent and barely changes the tangent.
float4 unpack_tangent(uint value) {
    return float4(decode_octahedral(unpack_snorm2(value)), (value & 1) != 0 ? -1.0 : 1.0);
}
