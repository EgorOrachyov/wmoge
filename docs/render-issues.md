# Render issues

Decisions and problems found while implementing the [renderer](design/render.md) that the owner should review. Each entry names the choice already in the code, so work did not have to stop. Remove an entry once it is settled and, where needed, recorded in the design.

## Decisions to confirm

### Render contract (#121)

- **Renderers are chosen by name.** `RendererDesc::implementation` selects a type registered with `RenderSystem::add_renderer_type`. An enum would need a change in `render` for each plugin.
- **`schema` is a dependency of `render`**, because settings and asset types are generated from schemas.
- **The geometry memory has a fixed split**: 25% positions, 35% attributes and 40% indices. Content with many vertex colors or few indices wastes some of it. Settings for each part are the alternative.
- **The CPU keeps a copy of each instance**, 144 bytes, so changed custom values or flags upload the whole instance. This costs 19 MB per scene with 131,072 instances. Separate uploads for each field would save it but add shaders.
- **Each draw set owns its groups.** Two sets that share a mesh but differ in one material do not share the other groups. This creates a few more commands and keeps adding and removing simple.
- **Cutout needs texture slot 15 and parameter 63** of the material table, because depth passes run no material graph. Sparkles use parameter 62. Graphs can use 15 textures and 62 numbers.

### Meshes and textures (#122)

- **Skin weights are dropped with a warning** until [skinned meshes](design/animation.md#skinned-meshes) are implemented in M10. Cube maps and texture arrays cannot be imported yet. The loader supports them.
- **Submeshes have no bounds of their own**, unlike in the first design. Culling works per instance, so nothing would use them.
- **One part has at most 32 MB**, because it must fit into the upload memory. A compressed texture of 8192 pixels is 64 MB, so cooking limits textures to 4096 pixels by default. Uncompressed ones reach the limit at 2896 pixels.
- **Default quality of BC7**: two kinds of blocks instead of eight. A texture of 2048 pixels takes about 6 s on one core. `quality: 0.5` uses all kinds, takes about 57 s and gains about 1 dB in PSNR.

### Materials (#123)

- **Overrides have their own small structs**, because an instance cannot change the filter, wrap mode or use of a texture. The design used the structs of the material.
- **An instance can replace the cutout texture.** Otherwise each leaf texture would need its own material and pipelines.
- **A parameter has one to four plain numbers** and no type such as color. An editor needs marks for colors and for `impostor_tint`, which can be added to the schema later.
- **Shader libraries of materials contain no names or source**, in contrast to the engine shaders. RenderDoc shows only the compiled code. A target with debug information could be added.
- **`material_tools` finds the engine shaders in the source folder of its build.** An installed SDK needs the folder from `MaterialToolsDesc::engine`, and the installation does not contain the declarations yet.

### Simulation (#132)

- **The systems for children run on one thread.** Each child searches its root, which reads the component that the system writes. 10,000 moving children take 0.5 ms for `Transform` and 0.5 ms for `DrawTransform` in Development. Running them in parallel would need a third component with the intermediate result.
- **Children are compared instead of skipped.** Every child is calculated in every frame, but only written if it differs. Checking all parents for changes reads the same memory and saves little.

### Rendering worlds (#136)

- **`render_begin` is a job of its own.** The design swapped the packets in `begin_frame`, but `runtime` may not depend on `render`.
- **`render_prepare` only chooses streaming levels.** Culling on the CPU takes about 1 ms for 20,000 objects in Debug and stays in `render_build` until [GPU culling](design/render-geometry.md) replaces most of it.
- **One `FrameRenderer` draws one world into one window.** An editor with several views needs more.
- **A packet accepts at most 128 writing workers.** A machine with more stops with an error. The limit costs 8 KB per packet and can be raised.
- **`Camera` has no far distance**, because depth is infinite. Fog hides distant objects.
- **Files can leave out the last elements of fixed arrays.** Otherwise, each `MeshRenderer` would have to list 8 materials. This applies to all schemas.
- **`WorldLook` holds sky and post-process settings** until volumes and the sky component exist.

### Deferred renderer (#137)

- **All renderers share their pipelines** through a `PipelineCache` in `RenderSystem`. The design did not say who owns them.
- **Debug views need three shaders**, because one shader file has one set of bindings: surfaces, textures, and geometry for overdraw and wireframe.
- **Overdraw and wireframe ignore cutouts.** They draw leaves as full triangles, which is also closer to their real cost in the G-buffer.
- **The texture viewer cannot show textures of whole numbers**, such as object numbers, and no single layers of arrays yet.
- **Materials cook the G-buffer, depth, forward and transparent passes by default**, so a program can use both renderers. A [project](design/app.md#project) that names its renderers leaves out the others.
- **GPU times are also measured without Tracy** in Debug and Development, for the menu. This costs two timestamps per pass.

### Culling on the GPU (#138)

- **Transparent objects are culled and sorted in `render_build`**, not in `render_prepare`, because only the renderer knows its camera. Only objects with transparent parts are visited.
- **Commands keep their order**, which needs a second sum over the groups. Taking the next free place is simpler, but surfaces at equal depth would flicker.
- **Small tables are uploaded as a whole** when a new combination of mesh and materials appears, because its groups move all others in the sorted order. 5,000 groups need about 260 KB.
- **Occluders are at least 5% of the image height in radius**, at most 4,096 submeshes for each of the three pipelines. The value is a tweakable and needs tuning with real scenes.
- **Bounds are spheres.** Long objects such as walls hide well, but are hidden late themselves. Boxes need 12 more bytes per mesh and a longer test.
- **Culling on the CPU stays as a debug switch** and does not exist in Shipping. `RendererPreview` always uses it.
- Measured on an RTX 3060 at 1024 × 1024 in Development, in a town of houses with small objects between them:

| Instances | Path | CPU | GPU | Drawn triangles |
| --- | --- | --- | --- | --- |
| 10,000 | GPU culling | 0.01 ms | 0.57 ms | 0.4 million |
| 10,000 | CPU, without occluders | 0.22 ms | 3.1 ms | 11.6 million |
| 100,000 | GPU culling | 0.01 ms | 2.1 ms | 4.4 million |
| 100,000 | CPU, without occluders | 3.0 ms | 27.6 ms | 115 million |

### Image effects (#140)

- **AgX looks pale.** This is its neutral style. Games usually raise `contrast` to about 1.2 to 1.4. The default stays 1, and a better one should be chosen with real scenes.
- **`AgX` replaces the old curve in all renderers.** Very bright colors turn white now, as on film.
- **The history stores depth as alpha**, so TAA needs no second texture. Moving objects are compared as if they stood still, which is close enough at normal speeds.
- **The exposure is written into the view on the GPU**, because all shaders read it there. The alternative is another binding in every material shader. `RendererPreview` supports only the fixed exposure.
- **The reactive mask is a second target of transparent materials.** Cooked materials are made again once. `RendererPreview` fills it too and ignores it.
- **A cut takes the new exposure at once** and does not adapt slowly.
- **Dithering is always on** and changes colors by at most half a step of 8 bits.
- **The color table of an artist is a 2D strip**, because the texture importer makes no 3D textures.
- **A frame is recorded in at most 16 batches** (`FrameRendererDesc::max_batch_count`). Before, every pass had its own command buffer, and a frame with 32 or more passes stopped the program when one thread recorded all of them.
- **The panel `Render/Image` is not checked by eye.** The screen of the test computer was locked. Its values and the drawing of the menu are covered by tests.
- **Defaults**: TAA on, ambient occlusion 1, bloom 0.04, fixed exposure at EV 14. Chromatic aberration, vignette and grain are off.
- **Automatic exposure ignores the darkest 40% and the brightest 5%** of the pixels. Both are tweakables. Please check dark rooms by eye, because tests only cover the limits.
- **Ambient occlusion does not change `RendererPreview`** and is weak at very low resolutions, where a corner has only a few pixels.
- Measured on an RTX 3060 at 1024 × 1024 in Development: TAA 0.21 ms, ambient occlusion 0.35 ms, bloom 0.13 ms, exposure 0.04 ms, tone mapping 0.06 ms.

### View cells and shadows (#139)

- **A full atlas makes all tiles smaller** before any light loses its shadow. The design only named the second step.
- **The cascades are four parts of one texture**, not an array. RDG cannot draw into single layers, and one pass is enough this way.
- **Lights, tiles and updates are chosen in `render_build`**, not in `render_prepare`, because only the renderer knows its camera.
- **`LightDesc::up` is new.** Without it, the rotation of a pattern is unknown.
- **A loaded finer LOD does not draw cached shadows again.** The difference is small, and the next change fixes it.
- **Shadows are compared in the shader** after a gather, not by a comparison sampler. Scenes without shadows then need no extra texture. It costs a little more per sample.
- **Shadow quality sets 2, 4 or 8 samples**, each with four texels. Bias, softness and the shadow distance of 150 m are tweakables and need tuning with real scenes.
- **Shadow maps use 32 bits.** 16 bits would halve the 192 MB, but need a larger bias.
- **Lists for culling have room for all shadow tiles** of a frame, about 20 MB.
- Measured on an RTX 3060 at 1024 × 1024 in Development, with 300 static boxes and 200 small lights of which 162 are visible: view cells 0.07 ms, lighting 0.42 ms. With 12 more large lights with shadows: lighting 0.66 ms, no shadow pass while nothing moves, 0.1 ms with a moving object. With detailed objects, [static objects](design/world.md#static-objects) save 0.35 ms of 0.83 ms while one object moves near 6 of these lights. Four cascades take 0.09 ms, the sun 0.1 ms in lighting. The CPU needs about 0.03 ms.

### Decals, fake lights and flares (#141)

- **A placed decal is a `DecalInstanceDesc`**, because the description generated for the asset `Decal` is already called `DecalDesc`.
- **Too many decals in the view hide those with the lowest priority**, then the smallest ones, with one warning in the log.
- **Lamps smaller than about four pixels have weaker sparkles and can flicker slightly**, because the G-buffer has no antialiasing. Flames and other transparent objects sparkle only above `threshold`, because they are not in the G-buffer.
- **Fog does not dim flares yet.** This follows with [fog](design/render-atmosphere.md).
- **`.wgdecal` and `.wgflare` are registered by `material_tools`.** They only need their fields, so a module of their own would be empty.
- The switch-off size, the speed of fading and the rays of the default star are constants. Please check their look with real scenes.
- Measured on an RTX 3060 at 1024 × 1024 in Development: 1,000 overlapping decals 0.15 ms, 800 visible fake lights 0.65 ms, sparkles 0.13 ms, 40 flares 0.03 ms. The CPU needs 0.06 ms for the decals and 0.06 ms for the fake lights.

### Lens and screen effects (#142)

- **The lens imitates a 24 mm high sensor.** Focus distance and f-stop therefore behave as on a full-frame camera. Games often want more blur than is realistic, which needs f-stops below 1.
- **The blur is limited to 2.5% of the image height** in both directions (tweakable). More looks grainy, because each pixel takes a fixed number of samples.
- **Transparent objects have the blur and motion of the surface behind them.** They are not in the depth texture. Smoke in front of a far wall is blurred with the wall.
- **Motion blur sees only the last frame.** Fast rotation becomes a straight line, which is usual.
- **Effects after tone mapping work on finished sRGB colors**, like a color table. A mixture of two colors is therefore slightly darker than with light.
- **Between three color tables, only the two strongest are mixed.** This happens only where the borders of several volumes meet.
- **At most 32 volumes can contain the camera at once**, with one warning in the log.
- **An effect has no access to the history** or to results of other passes. Effects with several passes remain out of scope.
- The settings and the debug view `Focus` are in the menu, but not checked by eye.
- Measured on an RTX 3060 at 1024 × 1024 in Development: depth of field 0.8 ms, motion blur 0.47 ms, a changing color table 0.013 ms, a screen effect 0.03 ms, or 0.1 ms with a blur of 16 samples. Without strength, a screen effect adds no pass. Steady frames allocate no memory.

### Baking (#143)

- **Please look at a baked scene.** Tests compare rooms with calculated values, color bleeding and separation, but no reference image of another renderer exists.
- **Results belong to the file with the probe**, a region or the scene. They then load with it. The design said the scene.
- **A region with probes must name its scene** in the new field `scene`. Otherwise cooking the region could not find the other files.
- **`bake` is a field of the component** and not of `LightDesc`, because the renderer does not need it. `Full` lights are not sent to it.
- **Names of light groups** (#162) are checked with the scene and not with its regions, because only the scene lists them. The renderer knows only numbers. Lamps are dimmed on the CPU while their list is written, glowing meshes in their shaders.
- **Unlit materials of a group are dimmed as a whole**, not only their emission.
- **Lights that should be baked but can move** give a warning while cooking. It repeats only when their file is cooked again.
- Measured on an RTX 3060 at 128 × 128 in Development, 212 lights in 6 groups, 12 of them with shadows: a frame takes 0.22 ms on the GPU, no matter if the groups change. No shadow is drawn again and no memory is allocated. CPU times were not measured.
- **Reflections assume a sky of 100 nits** to weigh it against the lamps, because their cubemap has no groups. In a room with a large window and lamps, one of both is wrong when the other changes.
- **Cubemaps are divided by the average light at their position** for each color, so that the probe light can be multiplied again. Their colors change with the lamps, their shape does not.
- **The tracer knows only diffuse reflection.** A mirror or polished metal spreads light like paint. Transparent materials block no light and add none.
- **Materials are evaluated on 64 × 64 pixels over UV 0 to 1** without world position. Graphs that use the position bake a wrong color.
- **Cooking and packaging bake missing light themselves**, if the tool can start a GPU. The launcher cannot, so it reports a missing result.
- **The asset tool links the plugins `light_baking` and `rhi_vulkan` directly** until it loads development plugins.
- **Emission loses precision in the G-buffer format**, up to 1.6% in blue.
- This answers #23: a path tracer of our own in compute shaders, without ray tracing hardware. Hardware support would make it faster, but not better.
- Measured on an RTX 3060 in Development, a room with 3,012 objects: 10,648 probes with 5 groups and 4,096 paths for each probe take 6.7 s and give 1.28 MB. Tracing needs 5.6 MB of GPU memory besides the scene. A reflection of 256 pixels takes 3.5 s, mostly for filtering and compressing on the CPU.

### Probes and reflections (#144)

- **Volumes and reflections belong to one scene**, each with its own atlas. Two worlds with baked light need the memory twice.
- **The atlas is never tidied up.** After many regions have been loaded and unloaded, a large volume may find no space although enough probes are free. The log reports it. Raise `max_probes` if it happens.
- **More than 64 changed volumes are spread over several frames.** A fast change of the sky then arrives in waves.
- **Cubemaps must have 256 × 256 pixels** with 7 mips, as baking creates them. Others are rejected.
- **Reflections of the image work at half resolution** and only for what the camera sees. They end softly at its border. Thin objects can have gaps.
- **Objects in motion leave a faint trace in rough reflections** for about 20 frames. Less would flicker.
- **The filter trusts that the mirrored object stands still.** A moving object in a smooth floor is slightly blurred.
- **Transparent objects and the forward path show only cubemaps**, as designed.
- The thickness of surfaces (0.3 m) and the speed of the history are tweakables. Please check both with real rooms.
- Measured on an RTX 3060 at 1024 × 1024 in Development: probe light 0.05 ms in the lighting and as much in the reflections, 61 visible volumes 0.2 ms together, a cubemap 0.03 ms, reflections of the image 0.23 ms. New group colors for 10,000 probes with 5 groups stay below 0.02 ms. Steady frames allocate no memory.

### Fog (#145)

- **`Remove` clears all larger volumes**, not only the height fog. The design left the order open. A priority could be added to the component later.
- **Lamps do not light fog behind the grid**, more than 64 m away. Their beams fade with the end of the grid. Shadows of the sun end there too.
- **Slow lights fade in fog for about half a second** when they are switched off. Lamps that flicker should set `fast_in_fog`.
- **The narrow start of a beam looks a little jagged** up close, because a cell is larger than the beam there.
- `fast_in_fog` costs about 0.25 ms for a flashlight, other lights almost nothing.
- Measured on an RTX 3060 at 1024 × 1024 in Development, high quality: height fog with 8 shadowed lamps 0.28 ms, with the sun 0.32 ms, with 58 lights and 30 volumes with noise 0.39 ms, plus 0.025 ms for the view cells. The CPU needs 0.01 ms. Steady frames allocate no memory.

### Sky and clouds (#146)

- **The CPU calculates the ambient light and the light of the sun at the ground.** It takes 0.07 ms in a frame in which the sun has moved by more than the hundredth part of a degree, and 0.46 ms while the density of the air changes, otherwise nothing. Reading the sky from the GPU would save this but arrive some frames late.
- **The moon replaces the sun.** There is one directional light, so both never shine together. Game code switches at dusk.
- **Noise for clouds is created with the first clouds**, not at startup as the design said. Games without clouds save 4 MB.
- **Shadows of clouds repeat every 16 km**, which is visible only from high places.
- **The shape of clouds is a first version.** It has one profile for all kinds and looks soft up close. An artist should tune it with a weather map.
- **Gusts of wind are in the settings but have no effect yet**, because only plants and particles will use them.
- Measured on an RTX 3060 at 1024 × 1024 in Development, high quality: clear sky with haze 0.12 ms, with clouds up to 0.41 ms, a closed room 0.07 ms. A change of the air adds 0.32 ms for the tables. Steady frames allocate no memory.

### Light and reflections of the sky (#163)

- **Light from above and below uses the curve of light probes.** Roofs get 8 to 17 % more light than an exact calculation would give, in exchange for one formula in all shaders.
- **Baked light of the sky group follows only the color from above**, so existing bakes stay valid.
- **The ground color replaces the lower half of panoramas** in reflections, because `ground_color` defines the light from below for all skies. The visible background still shows the whole image.
- **Reflected clouds have no haze in front of them.** This is hard to see at 64 pixels per side.
- **Each renderer has its own cubemap**, because clouds and altitude depend on the camera. Three textures take about 0.7 MB. Previews and baking do not draw one.
- **The reflection follows a change after five frames.** Camera cuts and another kind of sky update it in a single frame. Small changes are ignored: a tenth of a degree for the sun, 1 % for light, 10 m of altitude and clouds that moved by 2 % of their height.
- Measured on an RTX 3060 at 128 × 128 in Development: nothing in steady frames. While the sun moves 0.05 ms per frame, a whole update in one frame 0.18 ms, with clouds up to 0.6 ms. No frame allocates memory. The time on the CPU was not measured.

### Pipelines at the start of the game (#71)

- **`render` now depends directly on `io`**, which it already used through `asset`. `DriverCache` reads and writes the file, so programs need only a few lines.
- **Materials load as normal assets**, including the small base parts of their textures. This needs no second way to read packages, but each group of 32 takes a few frames.
- **A cache file above 256 MB is ignored**, because drivers never remove old pipelines from it. This matters mostly in Development, where shaders change all the time.
- **Programs that get the device from the plugin `rhi_vulkan` have no cache yet**, for the same reason as with the [render settings](#known-problems). `wmoge_sample_render` shows the whole procedure.
- **Pipelines of the engine are created one after another** when the renderer starts, 0.5 s of a cold start. Background jobs could shorten this.
- Measured with the packaged render sample in Development on an RTX 3060, without the driver's own cache on disk: a cold start needs 0.36 s for the device and the render system, 0.55 s for the renderer and 0.44 s to create the pipelines of three materials and effects, 1.35 s in total. With the saved cache of 0.6 MB it needs 0.28 s and 0.06 s and skips the last step, 0.34 s in total.

### FSR (#147)

- **The plugin contains only the shaders of AMD**, version 3.1 from FidelityFX SDK 1.1.4, and runs them in our render graph. The library of AMD would bring its own Vulkan backend with its own memory. Updates need a look at the order of the passes.
- **Two passes of AMD that build whole mip chains are replaced** by one that writes the three mips that are used. The calculation of an exposure is left out, because the image already contains ours.
- **The application passes the plugin to `RenderSystem::set_upscaler`** with the bytes of `fsr.wgshaders`. This is one upscaler for the program. With DLSS or XeSS, it would become a list with names like the renderers.
- **`FSR_SHARPNESS` is a tweakable with 0.5**, not a setting for players.
- **Thin lines below a pixel can show dots at a scale of 0.5.** It was seen in a still scene. Other scenes were not compared.
- Error against an image with four samples per pixel, for still objects and thin bars at 128 × 128 (TAA / FSR): 4239 / 1221 at a scale of 0.5, 2277 / 935 at 0.67 and 672 / 498 at 1. Between two images at 0.67, thin bars change by 0.39 / 0.11 on average. The largest change of one pixel is 15 / 35.
- Measured on an RTX 3060 at 1440 × 1440, as many pixels as 1080p, in Development: FSR takes 0.73 ms at 0.5, 0.87 ms at 0.67 and 1.21 ms at 1. TAA takes 0.18 ms at 0.67 and 0.39 ms at 1. In the simple test scene, FSR costs more than the lower resolution saves. It pays off only in expensive scenes. Steady frames allocate no memory.

## Known problems

- **The plugin `rhi_vulkan` does not know the render settings.** Programs that register the device themselves pass `get_frame_data_size`. With the plugin, the frame memory stays at 16 MB, which is too little if all 131,072 objects move and 8 MB are uploaded in the same frame.
- **The validation layer on the development machine is old** (1.3.224). It reports false errors about pipelines of different render passes and about textures in the bindless table, which the Vulkan device hides for old layers. Mesh shaders stay off with it. Updating the Vulkan SDK removes the need.
- **The NVIDIA driver 551.76 can crash when tests create one device after another.** It happens in about 5 % of the runs of `wmoge_rhi_vulkan_tests` while all cores are busy, in a thread of the driver (`nvoglv64.dll`) during the start of a device. Games create only one. Repeat the test if it ends with an access violation.

## Not tested

- The frame rate of `wmoge_sample_render`. Remote Desktop limits the display to about 18 images per second. The CPU work is about 0.3 ms per frame in Development with 2,300 objects.
- Linux and macOS with a GPU. CI machines have none, so image tests skip themselves there.
