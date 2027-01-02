#include "occluders_cs.generated.hlsl"

#include "culling.hlsl"

[numthreads(64, 1, 1)]
void occluders_cs(uint index : SV_DispatchThreadID) {
    if (index >= constants.instance_count
        || (constants.uses_history != 0 && (visibility[index / 32] & (1u << (index % 32))) == 0)) {
        return;
    }

    const Instance instance = instances[index];
    if ((instance.flags & INSTANCE_VISIBLE) == 0 || get_deformation(instance) != DEFORMATION_STATIC) {
        return;
    }

    const CullView  view   = cull_views[0];
    const MeshEntry mesh   = meshes[instance.mesh];
    const float4    sphere = get_world_sphere(instance, mesh);
    const float     size   = get_screen_size(view, sphere);
    const uint      lod    = select_lod(mesh, size);
    if (size < constants.min_size || lod >= mesh.lod_count || !is_in_view(view, sphere)) {
        return;
    }

    const uint submeshes = mesh.submeshes[lod];
    const uint first     = draw_sets[instance.draw_set] + (submeshes & 0xFFFF);
    for (uint i = 0; i < (submeshes >> 16); ++i) {
        const DrawGroup group = draw_groups[first + i];
        if ((group.flags & (GROUP_TRANSPARENT | GROUP_CUTOUT)) != 0) {
            continue;
        }

        const uint list = (group.flags & GROUP_TWO_SIDED) != 0 ? 1 : (group.flags & GROUP_MIRRORED) != 0 ? 2 : 0;
        uint       place;
        InterlockedAdd(counts[list], 1, place);
        if (place >= constants.max_draws) {
            return; // The draw ignores the excess of the count.
        }

        place += list * constants.max_draws;

        DrawItem item;
        item.instance        = index;
        item.material        = material_slots[instance.first_slot + group.slot];
        item.first_vertex    = mesh.first_vertices[lod];
        item.first_attribute = mesh.first_attributes[lod];
        items[place]         = item;

        DrawIndexedCommand command;
        command.index_count    = group.index_count;
        command.instance_count = 1;
        command.first_index    = mesh.first_indices[lod] + group.first_index;
        command.vertex_offset  = 0;
        command.first_instance = place;
        commands[place]        = command;
    }
}
