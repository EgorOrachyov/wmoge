# Render issues

Decisions and problems found while implementing the [renderer](design/render.md) that the owner should review. Each entry names the choice already in the code, so work did not have to stop. Remove an entry once it is settled and, where needed, recorded in the design.

## Decisions to confirm

### Render contract (#121)

- **Renderers are chosen by name.** `RendererDesc::implementation` selects a type registered with `RenderSystem::add_renderer_type`. An enum would need a change in `render` for each plugin.
- **`schema` is a dependency of `render`**, because settings and asset types are generated from schemas.
- **The geometry memory has a fixed split**: 25% positions, 35% attributes and 40% indices. Content with many vertex colors or few indices wastes some of it. Settings for each part are the alternative.
- **The CPU keeps a copy of each instance**, 144 bytes, so changed custom values or flags upload the whole instance. This costs 19 MB per scene with 131,072 instances. Separate uploads for each field would save it but add shaders.
- **Each draw set owns its groups.** Two sets that share a mesh but differ in one material do not share the other groups. This creates a few more commands and keeps adding and removing simple.
- **Cutout needs texture slot 15 and parameter 63** of the material table, because depth passes run no material graph. Graphs can use 15 textures and 63 numbers.

## Known problems

- **Mirrored instances** (negative scale) show their back faces, because the winding flips. Draw groups would need to separate them, or cooking could forbid negative scale.
- **A graph that cannot be compiled loses its uploads**, because the scene regards the data as copied. This happens only if the device runs out of memory for temporary textures.
- **Uploads share the frame memory of the device** (`DeviceDesc::frame_data_size`, 16 MB). A frame that moves all 131,072 objects needs about 7 MB for transforms alone. If the memory is full, new data waits, but draw lists fail and the image is missing. The memory should follow the render settings once `runtime` creates the device.
- **The validation layer on the development machine is old** (1.3.224). It reports three false errors about pipelines of different render passes, which the Vulkan device hides for layers before 1.3.226. Updating the Vulkan SDK removes the need.

## Not tested

- The frame rate of `wmoge_sample_render`. Remote Desktop limits the display to about 18 images per second. The CPU work is about 0.3 ms per frame in Development with 2,300 objects.
- Linux and macOS with a GPU. CI machines have none, so image tests skip themselves there.
