// Path tracing through a tree of boxes. It needs no ray tracing hardware.
#pragma once

static const float PI               = 3.14159265;
static const uint  LIGHT_GROUPS     = 8;
static const uint  SKY_GROUP        = 7;
static const uint  MAX_BOUNCES      = 8;
static const uint  STACK_SIZE       = 64;
static const float SURFACE_DISTANCE = 0.002; // Meters between a surface and the rays that leave it.
static const float INFINITE         = 1e30;

struct Random {
    uint state;

    // Generator `pcg` by Mark Jarzynski and Marc Olano.
    float next() {
        state           = state * 747796405 + 2891336453;
        const uint word = ((state >> ((state >> 28) + 4)) ^ state) * 277803737;
        return float(((word >> 22) ^ word) >> 8) / 16777216.0;
    }

    float2 next2() {
        const float x = next();
        return float2(x, next());
    }
};

Random make_random(uint a, uint b) {
    Random random;
    random.state = a * 2654435761 + b * 3266489917 + 374761393;
    random.next();
    return random;
}

struct Hit {
    uint   triangle_index;
    float  distance;
    float2 weights; // Of the second and third corner.
    bool   is_back;
};

float2 get_uv(BvhTriangle item, float2 weights) {
    return item.uv_a * (1.0 - weights.x - weights.y) + item.uv_b * weights.x + item.uv_c * weights.y;
}

uint2 get_texel(BvhTriangle item, float2 weights) {
    const TraceScene info  = scene[0];
    const uint2      tile  = uint2(item.tile % info.tiles_per_row, item.tile / info.tiles_per_row);
    const uint2      place = uint2(frac(get_uv(item, weights)) * info.tile_size);
    return (tile * info.tile_size) + min(place, info.tile_size - 1);
}

// Distance at which a ray enters a box, or INFINITE.
float enter_box(BvhNode node, float3 origin, float3 inverse_direction, float max_distance) {
    const float3 a     = (node.minimum - origin) * inverse_direction;
    const float3 b     = (node.maximum - origin) * inverse_direction;
    const float3 low   = min(a, b);
    const float3 high  = max(a, b);
    const float  first = max(max(low.x, low.y), max(low.z, 0.0));
    const float  last  = min(min(high.x, high.y), min(high.z, max_distance));
    return first <= last ? first : INFINITE;
}

// Find the first surface, or any surface for shadows.
bool trace(float3 origin, float3 direction, float max_distance, bool finds_any, out Hit hit) {
    hit                = (Hit)0;
    hit.distance       = max_distance;
    bool is_found      = false;
    if (scene[0].triangle_count == 0) {
        return false;
    }

    // Zeros would make the slabs undefined.
    const float3 safe    = direction + (1.0 - abs(sign(direction))) * 1e-12;
    const float3 inverse = 1.0 / safe;
    uint         stack[STACK_SIZE];
    uint         count   = 0;
    uint         current = 0;
    if (enter_box(nodes[0], origin, inverse, max_distance) == INFINITE) {
        return false;
    }

    while (true) {
        const BvhNode node = nodes[current];
        if (node.count == 0) {
            const float left  = enter_box(nodes[node.first], origin, inverse, hit.distance);
            const float right = enter_box(nodes[node.first + 1], origin, inverse, hit.distance);
            const uint  near  = left <= right ? node.first : node.first + 1;
            const uint  far   = left <= right ? node.first + 1 : node.first;
            if (max(left, right) < INFINITE && count < STACK_SIZE) {
                stack[count++] = far;
            }

            if (min(left, right) < INFINITE) {
                current = near;
                continue;
            }
        }

        for (uint i = node.first; i < node.first + node.count; ++i) {
            const BvhTriangle item        = triangles[i];
            const float3      across      = cross(direction, item.edge_b);
            const float       determinant = dot(item.edge_a, across);
            if (abs(determinant) < 1e-12) {
                continue;
            }

            const float3 offset   = origin - item.corner;
            const float  u        = dot(offset, across) / determinant;
            const float3 second   = cross(offset, item.edge_a);
            const float  v        = dot(direction, second) / determinant;
            const float  distance = dot(item.edge_b, second) / determinant;
            if (u < 0.0 || v < 0.0 || u + v > 1.0 || distance <= 0.0 || distance >= hit.distance) {
                continue;
            }

            if (materials[get_texel(item, float2(u, v))].a < 0.5) {
                continue;
            }

            hit.triangle_index = i;
            hit.distance       = distance;
            hit.weights        = float2(u, v);
            hit.is_back        = determinant < 0.0 && item.two_sided == 0;
            is_found           = true;
            if (finds_any) {
                return true;
            }
        }

        if (count == 0) {
            break;
        }

        current = stack[--count];
    }

    return is_found;
}

float3 get_sphere_direction(float2 value) {
    const float z      = 1.0 - 2.0 * value.x;
    const float radius = sqrt(max(1.0 - z * z, 0.0));
    return float3(radius * cos(2.0 * PI * value.y), radius * sin(2.0 * PI * value.y), z);
}

// Direction around a normal. Its probability is proportional to the cosine.
float3 get_diffuse_direction(float3 normal, float2 value) {
    const float3 direction = normal + get_sphere_direction(value) * 0.9999;
    return normalize(direction);
}

// Light that arrives from a light without obstacles, on a surface that faces it. Same formulas as in lights.hlsl.
float3 get_arriving_light(BakeLight light, float3 position, out float3 to_light, out float distance) {
    if (light.range == 0.0) {
        to_light = -light.direction;
        distance = INFINITE;
        return light.intensity;
    }

    const float3 offset           = light.position - position;
    const float  distance_squared = max(dot(offset, offset), 1e-8);
    distance                      = sqrt(distance_squared);
    to_light                      = offset / distance;
    const float ratio             = distance_squared / (light.range * light.range);
    const float window            = saturate(1.0 - ratio * ratio);
    const float cone              = saturate(dot(light.direction, -to_light) * light.cone_scale + light.cone_offset);
    return light.intensity
           * (window * window * cone * cone / max(distance_squared, max(light.source_radius * light.source_radius, 1e-4)));
}

struct LightSample {
    float3 light; // Lux on a surface that faces it.
    float3 to_light;
    uint   group;
};

// Choose one of the first lights at random, more often a strong one, and test its shadow. The average is exact.
// A normal of zero receives light from all sides.
LightSample sample_lights(uint light_count, float3 position, float3 normal, inout Random random) {
    LightSample result   = (LightSample)0;
    float       distance = 0.0;
    float       total    = 0.0;
    float       chosen   = 0.0;
    float       radius   = 0.0;
    for (uint i = 0; i < light_count; ++i) {
        float3       to_light;
        float        light_distance;
        const float3 light  = get_arriving_light(bake_lights[i], position, to_light, light_distance);
        const float  cosine = any(normal != 0.0) ? saturate(dot(normal, to_light)) : 1.0;
        const float  weight = dot(light, float3(0.2126, 0.7152, 0.0722)) * cosine;
        total += weight;
        if (weight > 0.0 && random.next() * total < weight) {
            result.light    = light * cosine;
            result.to_light = to_light;
            result.group    = bake_lights[i].light_group;
            distance        = light_distance;
            radius          = bake_lights[i].source_radius;
            chosen          = weight;
        }
    }

    if (chosen > 0.0) {
        result.light *= total / chosen;
        float3 target = result.to_light;
        if (distance < INFINITE) {
            // A point on the source makes the shadow soft.
            const float3 offset = result.to_light * distance + get_sphere_direction(random.next2()) * radius;
            distance            = length(offset);
            target              = offset / distance;
        }

        Hit hit;
        if (trace(position + normal * SURFACE_DISTANCE, target, distance * 0.999, true, hit)) {
            result.light = 0.0;
        }
    }

    return result;
}

// Light that arrives along a ray, apart for each group. The sky has a luminance of one.
struct PathLight {
    float3 groups[LIGHT_GROUPS];
    bool   starts_behind; // The ray first meets the back of a surface.
};

PathLight trace_path(float3 origin, float3 direction, inout Random random) {
    PathLight result;
    for (uint i = 0; i < LIGHT_GROUPS; ++i) {
        result.groups[i] = 0.0;
    }

    result.starts_behind = false;
    float3 strength      = 1.0;
    for (uint bounce = 0; bounce < MAX_BOUNCES; ++bounce) {
        Hit hit;
        if (!trace(origin, direction, INFINITE, false, hit)) {
            result.groups[SKY_GROUP] += strength;
            break;
        }

        if (hit.is_back) {
            result.starts_behind = bounce == 0;
            break;
        }

        const BvhTriangle item  = triangles[hit.triangle_index];
        const uint2       texel = get_texel(item, hit.weights);
        result.groups[item.light_group] += strength * materials[texel + uint2(scene[0].emission_offset, 0)].rgb;
        strength *= materials[texel].rgb;

        float3 normal = normalize(cross(item.edge_a, item.edge_b));
        normal        = dot(normal, direction) < 0.0 ? normal : -normal;

        const float3      position = origin + direction * hit.distance;
        const LightSample light    = sample_lights(scene[0].light_count, position, normal, random);
        result.groups[light.group] += strength * light.light / PI;

        // End dark paths early and make up for it in the others.
        const float survival = bounce < 2 ? 1.0 : saturate(max(strength.r, max(strength.g, strength.b)) * 1.2);
        if (random.next() >= survival) {
            break;
        }

        strength /= survival;
        origin    = position + normal * SURFACE_DISTANCE;
        direction = get_diffuse_direction(normal, random.next2());
    }

    return result;
}
