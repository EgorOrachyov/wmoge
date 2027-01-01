#include "cull_cs.generated.hlsl"

#include "culling.hlsl"

[numthreads(64, 1, 1)]
void cull_cs(uint index : SV_DispatchThreadID) {
    if (index >= constants.instance_count) {
        return;
    }

    const Instance instance = instances[index];
    if ((instance.flags & INSTANCE_VISIBLE) == 0) {
        return;
    }

    const CullView  view   = cull_views[constants.view];
    const MeshEntry mesh   = meshes[instance.mesh];
    const float4    sphere = get_world_sphere(instance, mesh);
    const uint      lod    = select_lod(mesh, get_screen_size(view, sphere));
    if (lod >= mesh.lod_count || !is_in_view(view, sphere)) {
        return;
    }

    // Transparent parts are drawn from a list of the CPU.
    const uint submeshes  = mesh.submeshes[lod];
    const uint first      = draw_sets[instance.draw_set] + (submeshes & 0xFFFF);
    const uint end        = first + (submeshes >> 16);
    uint       item_count = 0;
    for (uint i = first; i < end; ++i) {
        item_count += (draw_groups[i].flags & GROUP_TRANSPARENT) == 0 ? 1 : 0;
    }

    if (item_count == 0) {
        return;
    }

    if (is_hidden(view, sphere, pyramid)) {
        InterlockedAdd(counters[COUNTER_HIDDEN], 1);
        return;
    }

    InterlockedOr(visibility[index / 32], 1u << (index % 32));

    uint used;
    InterlockedAdd(counters[COUNTER_ITEMS], item_count, used);
    if (used + item_count > constants.max_items) {
        InterlockedAdd(counters[COUNTER_SKIPPED], 1);
        return;
    }

    uint place;
    InterlockedAdd(counters[COUNTER_VISIBLE], 1, place);
    VisibleInstance entry;
    entry.instance = index;
    entry.lod      = lod | (constants.view << 8);
    visible[place] = entry;
    for (uint group = first; group < end; ++group) {
        if ((draw_groups[group].flags & GROUP_TRANSPARENT) == 0) {
            InterlockedAdd(group_counts[constants.view * constants.group_count + draw_groups[group].position], 1);
        }
    }
}
