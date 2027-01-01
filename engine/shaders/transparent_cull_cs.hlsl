#include "transparent_cull_cs.generated.hlsl"

#include "culling.hlsl"

[numthreads(64, 1, 1)]
void transparent_cull_cs(uint index : SV_DispatchThreadID) {
    if (index >= constants.count) {
        return;
    }

    DrawIndexedCommand command  = source[index];
    const Instance     instance = instances[items[command.first_instance].instance];
    const float4       sphere   = get_world_sphere(instance, meshes[instance.mesh]);
    if (is_hidden(cull_views[0], sphere, pyramid)) {
        command.instance_count = 0;
    }

    commands[index] = command;
}
