#include "cull_cs.generated.hlsl"

#include "culling.hlsl"

bool is_in_shadow(CullView view, Instance instance) {
    const bool is_static = (instance.flags & INSTANCE_STATIC) != 0;
    const uint unwanted  = is_static ? VIEW_ONLY_MOVING : VIEW_ONLY_STATIC;
    return (instance.flags & INSTANCE_CAST_SHADOW) != 0 && (view.flags & unwanted) == 0;
}

[numthreads(64, 1, 1)]
void cull_cs(uint index : SV_DispatchThreadID) {
    if (index >= constants.instance_count) {
        return;
    }

    const Instance instance = instances[index];
    if ((instance.flags & INSTANCE_VISIBLE) == 0) {
        return;
    }

    const bool     is_shadow = constants.view > 0;
    const CullView view      = cull_views[constants.view];
    if (is_shadow && !is_in_shadow(view, instance)) {
        return;
    }

    // Shadows use the detail that the camera sees.
    const MeshEntry mesh   = meshes[instance.mesh];
    const float4    sphere = get_world_sphere(instance, mesh);
    const uint      lod    = select_lod(mesh, get_screen_size(cull_views[0], sphere));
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

    if (!is_shadow) {
        if (is_hidden(view, sphere, pyramid)) {
            InterlockedAdd(counters[COUNTER_HIDDEN], 1);
            return;
        }

        InterlockedOr(visibility[index / 32], 1u << (index % 32));
    }

    uint used;
    InterlockedAdd(counters[COUNTER_ITEMS], item_count, used);
    if (used + item_count > constants.max_items) {
        InterlockedAdd(counters[COUNTER_SKIPPED], 1);
        return;
    }

    uint place;
    InterlockedAdd(counters[COUNTER_ENTRIES], 1, place);
    InterlockedAdd(counters[COUNTER_VISIBLE], is_shadow ? 0 : 1);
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
