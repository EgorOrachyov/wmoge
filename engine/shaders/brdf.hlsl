// Reflection of light on a surface. All renderers use these functions.
#pragma once

static const float PI = 3.14159265;

// Material values prepared for lighting.
struct Brdf {
    float3 diffuse;
    float3 specular; // Reflectance at a right angle.
    float  alpha;    // Square of the roughness.
};

Brdf make_brdf(float3 base_color, float metallic, float specular, float roughness) {
    Brdf result;
    result.diffuse  = base_color * (1.0 - metallic);
    result.specular = lerp((0.08 * specular).xxx, base_color, metallic);
    result.alpha    = max(roughness * roughness, 0.002);
    return result;
}

float distribution_ggx(float n_dot_h, float alpha) {
    const float a2 = alpha * alpha;
    const float d  = (n_dot_h * a2 - n_dot_h) * n_dot_h + 1.0;
    return a2 / (PI * d * d);
}

// Visibility term, which already contains the division by 4 (n.l) (n.v).
float visibility_smith(float n_dot_v, float n_dot_l, float alpha) {
    const float a2 = alpha * alpha;
    const float v  = n_dot_l * sqrt(n_dot_v * n_dot_v * (1.0 - a2) + a2);
    const float l  = n_dot_v * sqrt(n_dot_l * n_dot_l * (1.0 - a2) + a2);
    return 0.5 / max(v + l, 1e-5);
}

float3 fresnel_schlick(float3 f0, float v_dot_h) {
    const float factor = pow(1.0 - v_dot_h, 5.0);
    return f0 + (saturate(50.0 * f0.g) - f0) * factor;
}

// Reflected light for one unit of light along the direction l, including the cosine.
float3 evaluate_brdf(Brdf brdf, float3 n, float3 v, float3 l) {
    const float3 h       = normalize(v + l);
    const float  n_dot_l = saturate(dot(n, l));
    const float  n_dot_v = max(abs(dot(n, v)), 1e-4);
    const float  n_dot_h = saturate(dot(n, h));
    const float3 fresnel = fresnel_schlick(brdf.specular, saturate(dot(v, h)));
    const float3 specular =
        fresnel * (distribution_ggx(n_dot_h, brdf.alpha) * visibility_smith(n_dot_v, n_dot_l, brdf.alpha));
    return (brdf.diffuse * (1.0 - fresnel) / PI + specular) * n_dot_l;
}

// Part of even light from all directions that the surface mirrors, fitted by Karis.
float3 get_environment_reflectance(float3 f0, float roughness, float n_dot_v) {
    const float4 r   = roughness * float4(-1.0, -0.0275, -0.572, 0.022) + float4(1.0, 0.0425, 1.04, -0.04);
    const float  a   = min(r.x * r.x, exp2(-9.28 * n_dot_v)) * r.x + r.y;
    const float2 fit = float2(-1.04, 1.04) * a + r.zw;
    return f0 * fit.x + saturate(50.0 * f0.g) * fit.y;
}
