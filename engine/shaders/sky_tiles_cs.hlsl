#include "sky_tiles_cs.generated.hlsl"

#include "scene.hlsl"
#include "sky_tiles.hlsl"

[numthreads(1, 1, 1)]
void clear_cs() {
    arguments[0] = 0;
    arguments[1] = 1;
    arguments[2] = 1;
    arguments[3] = 0;
    arguments[4] = 14;
    arguments[5] = 1;
    arguments[6] = 0;
    arguments[7] = (uint(get_view().resolution.y) + 31) / 32;
    arguments[8] = 1;
}

[numthreads(8, 8, 1)]
void find_cs(uint2 tile : SV_DispatchThreadID) {
    const View  view  = get_view();
    const uint2 first = tile * SKY_TILE_SIZE;
    if (any(float2(first) >= view.resolution)) {
        return;
    }

    // Gathering at the corners of pixels reads four of them at once.
    bool has_sky = false;
    for (uint y = 1; y < SKY_TILE_SIZE && !has_sky; y += 2) {
        for (uint x = 1; x < SKY_TILE_SIZE; x += 2) {
            const float2 place = min(float2(first + uint2(x, y)), view.resolution - 0.5);
            has_sky = has_sky || any(depth.GatherRed(linear_clamp, place * view.pixel_size) == 0.0);
        }
    }

    mask[tile] = has_sky ? 1.0 : 0.0;
    if (has_sky) {
        uint index;
        InterlockedAdd(arguments[0], 1, index);
        tiles[index] = tile.x | tile.y << 16;
        arguments[3] = 24;
        arguments[6] = (uint(view.resolution.x) + 31) / 32;
    }
}
