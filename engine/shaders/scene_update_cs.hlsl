// Write records from frame memory into buffers that stay on the GPU.
#include "scene_update_cs.generated.hlsl"

uint get_record_address(uint record) {
    return source.Load(constants.first_target + record * 4) * constants.stride;
}

// Copy one word per thread.
[numthreads(64, 1, 1)]
void copy_cs(uint id : SV_DispatchThreadID) {
    const uint words  = constants.size / 4;
    const uint record = id / words;
    const uint word   = id % words;
    if (record < constants.count) {
        destination.Store(
            get_record_address(record) + constants.offset + word * 4,
            source.Load(constants.first_source + id * 4));
    }
}

static const uint TRANSFORM_SIZE     = 48;
static const uint MOVED_FRAME_OFFSET = 128;

// Move one instance per thread and keep its old transform.
[numthreads(64, 1, 1)]
void transforms_cs(uint id : SV_DispatchThreadID) {
    if (id >= constants.count) {
        return;
    }

    const uint address = get_record_address(id);
    for (uint row = 0; row < TRANSFORM_SIZE; row += 16) {
        destination.Store4(address + TRANSFORM_SIZE + row, destination.Load4(address + row));
        destination.Store4(address + row, source.Load4(constants.first_source + id * TRANSFORM_SIZE + row));
    }

    destination.Store(address + MOVED_FRAME_OFFSET, constants.frame);
}
