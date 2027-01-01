#include "probes_cs.generated.hlsl"

#include "trace.hlsl"

static const uint  PATHS            = 64;   // Of one group.
static const float PROBE_DISTANCE   = 0.05; // Meters between a probe and the next surface.
static const uint  VALUES_PER_PROBE = LIGHT_GROUPS * 4 + 1;

groupshared float3 g_light[PATHS][LIGHT_GROUPS];
groupshared float3 g_directions[PATHS];
groupshared float  g_behind[PATHS];
groupshared float3 g_full_light[PATHS];
groupshared float3 g_full_directions[PATHS];
groupshared uint   g_full_groups[PATHS];

float3 get_probe_position(uint probe) {
    const uint3  index = uint3(
        probe % constants.counts.x,
        probe / constants.counts.x % constants.counts.y,
        probe / (constants.counts.x * constants.counts.y)
    );
    const float3 place = (float3(index) / float3(constants.counts - 1) - 0.5) * constants.size;
    return constants.center
           + float3(
               place.x * constants.cosine + place.z * constants.sine,
               place.y,
               place.z * constants.cosine - place.x * constants.sine
           );
}

// Volumes often end at the walls of a room. Move a probe there in front of the surface, or it sees what is behind.
float3 leave_surfaces(float3 position) {
    for (uint i = 0; i < 24; ++i) {
        // Six directions with four starts each. A ray through the exact corner of a room could miss all walls.
        const uint axis      = i / 8;
        float3     direction = 0.0;
        float3     side      = 0.0;
        direction[axis]      = i % 2 == 0 ? 1.0 : -1.0;
        side[(axis + 1) % 3] = i % 4 < 2 ? 0.3 : -0.3;
        side[(axis + 2) % 3] = i % 8 < 4 ? 0.3 : -0.3;
        const float3 start   = position + (direction + side) * PROBE_DISTANCE;
        Hit          hit;
        if (trace(start, -direction, PROBE_DISTANCE * 2.0, false, hit) && !hit.is_back) {
            const BvhTriangle item    = triangles[hit.triangle_index];
            const float3      across  = normalize(cross(item.edge_a, item.edge_b));
            const float3      normal  = dot(across, direction) > 0.0 ? across : -across;
            const float3      surface = start - direction * hit.distance;
            position += normal * max(PROBE_DISTANCE - dot(position - surface, normal), 0.0);
        }
    }

    return position;
}

// Even distribution over the sphere, turned differently for each probe.
float3 get_path_direction(uint path, uint path_count, float2 shift) {
    return get_sphere_direction(
        float2(frac((float(path) + 0.5) / float(path_count) + shift.x), frac(float(path) * 0.61803399 + shift.y))
    );
}

// Each group traces 64 paths for one probe and adds them up.
[numthreads(PATHS, 1, 1)]
void probes_cs(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    const uint probe = constants.first_probe + group.x;
    if (probe >= constants.probe_count) {
        return;
    }

    const float3 position = leave_surfaces(get_probe_position(probe));
    const uint   path     = constants.first_batch * PATHS + thread;
    Random       common   = make_random(probe, 0);
    Random       random   = make_random(probe, path + 1);

    g_directions[thread]   = get_path_direction(path, constants.batch_count * PATHS, common.next2());
    const PathLight result = trace_path(position, g_directions[thread], random);
    for (uint i = 0; i < LIGHT_GROUPS; ++i) {
        g_light[thread][i] = result.groups[i];
    }

    // Lights without a runtime part also shine on the probe itself. Their light has one direction.
    const LightSample light   = sample_lights(scene[0].full_light_count, position, 0.0, random);
    g_behind[thread]          = result.starts_behind ? 1.0 : 0.0;
    g_full_light[thread]      = light.light / (4.0 * PI);
    g_full_directions[thread] = light.to_light;
    g_full_groups[thread]     = light.group;
    GroupMemoryBarrierWithGroupSync();

    const uint first = probe * VALUES_PER_PROBE;
    if (thread < LIGHT_GROUPS * 4) {
        const uint light_group = thread / 4;
        const uint axis        = thread % 4; // Zero is the average.
        float3     sum         = 0.0;
        for (uint i = 0; i < PATHS; ++i) {
            sum += g_light[i][light_group] * (axis == 0 ? 1.0 : g_directions[i][max(axis, 1) - 1]);
            if (g_full_groups[i] == light_group) {
                sum += g_full_light[i] * (axis == 0 ? 1.0 : g_full_directions[i][max(axis, 1) - 1]);
            }
        }

        sums[first + thread] += float4(sum, 0.0);
    } else if (thread == LIGHT_GROUPS * 4) {
        float sum = 0.0;
        for (uint i = 0; i < PATHS; ++i) {
            sum += g_behind[i];
        }

        sums[first + thread] += float4(sum, 0.0, 0.0, 0.0);
    }
}
