// Count, sum, write. The order of the commands is the same in every frame, so equal depth does not flicker.
#include "draw_lists_cs.generated.hlsl"

#include "culling.hlsl"

static const uint BLOCK_SIZE = 256; // Also in visibility_pass.cpp.

[numthreads(1, 1, 1)]
void sum_blocks_cs(uint block : SV_GroupID) {
    const uint end = min((block + 1) * BLOCK_SIZE, constants.entry_count);
    uint2      sum = 0;
    for (uint i = block * BLOCK_SIZE; i < end; ++i) {
        const uint count = group_counts[i];
        sum += uint2(count, count > 0 ? 1 : 0);
    }

    block_starts[block] = sum;
}

[numthreads(1, 1, 1)]
void sum_all_cs() {
    const uint block_count = (constants.entry_count + BLOCK_SIZE - 1) / BLOCK_SIZE;
    uint2      sum         = 0;
    for (uint block = 0; block < block_count; ++block) {
        const uint2 size    = block_starts[block];
        block_starts[block] = sum;
        sum += size;
    }

    starts[constants.entry_count] = sum;
    dispatch_arguments[0]         = (counters[COUNTER_ENTRIES] + 63) / 64;
    dispatch_arguments[1]         = 1;
    dispatch_arguments[2]         = 1;
}

[numthreads(1, 1, 1)]
void place_cs(uint block : SV_GroupID) {
    const uint end = min((block + 1) * BLOCK_SIZE, constants.entry_count);
    uint2      sum = block_starts[block];
    for (uint i = block * BLOCK_SIZE; i < end; ++i) {
        starts[i]        = sum;
        const uint count = group_counts[i];
        sum += uint2(count, count > 0 ? 1 : 0);
    }
}

// Write the command of one group, or nothing if none of its instances is visible.
[numthreads(64, 1, 1)]
void write_commands_cs(uint entry : SV_DispatchThreadID) {
    if (entry >= constants.entry_count) {
        return;
    }

    const uint      view        = entry / constants.group_count;
    const uint      position    = entry % constants.group_count;
    const uint      first_entry = view * constants.group_count;
    const DrawGroup group       = draw_groups[draw_order[position]];
    const uint      first       = first_entry + group.first_in_batch;
    const uint2     start       = starts[entry];
    if (position == group.first_in_batch) {
        command_counts[view * constants.batch_count + group.batch] =
            starts[first_entry + group.end_of_batch].y - start.y;
    }

    const uint instance_count = starts[entry + 1].x - start.x;
    if (instance_count == 0) {
        return;
    }

    DrawIndexedCommand command;
    command.index_count    = group.index_count;
    command.instance_count = instance_count;
    command.first_index    = meshes[group.mesh].first_indices[group.lod] + group.first_index;
    command.vertex_offset  = 0;
    command.first_instance = start.x;
    commands[first + start.y - starts[first].y] = command;
    if (view == 0) {
        InterlockedAdd(counters[COUNTER_COMMANDS], 1);
        InterlockedAdd(counters[COUNTER_TRIANGLES], instance_count * (group.index_count / 3));
    }
}

// Write one visible instance into the lists of its groups.
[numthreads(64, 1, 1)]
void write_items_cs(uint index : SV_DispatchThreadID) {
    if (index >= counters[COUNTER_ENTRIES]) {
        return;
    }

    const VisibleInstance entry     = visible[index];
    const Instance        instance  = instances[entry.instance];
    const uint            lod       = entry.lod & 0xFF;
    const uint            view      = entry.lod >> 8;
    const uint            submeshes = meshes[instance.mesh].submeshes[lod];
    const uint            first     = draw_sets[instance.draw_set] + (submeshes & 0xFFFF);
    for (uint i = 0; i < (submeshes >> 16); ++i) {
        const DrawGroup group = draw_groups[first + i];
        if ((group.flags & GROUP_TRANSPARENT) != 0) {
            continue;
        }

        // The counts go down to zero while the places are taken.
        const uint position = view * constants.group_count + group.position;
        uint       left;
        InterlockedAdd(group_counts[position], 0xFFFFFFFF, left);

        DrawItem item;
        item.instance        = entry.instance;
        item.material        = material_slots[instance.first_slot + group.slot];
        item.first_vertex    = meshes[instance.mesh].first_vertices[lod];
        item.first_attribute = meshes[instance.mesh].first_attributes[lod];
        items[starts[position].x + left - 1] = item;
    }
}
