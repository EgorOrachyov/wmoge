// Access to the common binding set.
#pragma once

#include "scene.generated.hlsl"

static const uint INSTANCE_VISIBLE = 1 << 0;

static const uint VERTEX_FORMAT_STATIC_COLOR_UV2 = 1;

View get_view() {
    return views[0];
}

uint get_vertex_format(Instance instance) {
    return (instance.flags >> 12) & 0xF;
}
