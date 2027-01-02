# Shaders

[Architecture](../architecture.md#rendering-pipeline) · [RHI](rhi.md) · [RDG](rdg.md) · [Build system](build-system.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

Engine shaders are written in HLSL. Users author materials, VFX, screen effects and UI Shaders as node graphs, from which tools generate HLSL. All shaders are compiled offline. **The runtime never compiles shaders.**

| Part | Location | Depends on | Responsibility |
| --- | --- | --- | --- |
| `shader` | L2 runtime module, `engine/code/runtime/shader/` | `core`, `rhi` | Read compiled shaders and select variants |
| `shader_tools` | Development module, `engine/code/dev/shader_tools/` | `shader`, `platform`, `io`, `jobs` as needed | Parse declarations, generate code, compile and cache |
| `wmoge_shader_compiler` | Command-line tool | `shader_tools` | Build engine shaders and generated files |

The build, the cooking tool and the editor share `shader_tools`, so all of them produce the same results.

```mermaid
flowchart LR
    Yaml[Declarations · YAML] --> Gen[Generated HLSL and C++]
    Graph[Node graph] --> Emit[Check domain, emit HLSL]
    Gen --> Compose[Compose variant]
    Code[Shader code · HLSL] --> Compose
    Emit --> Compose
    Compose --> Dxc[DXC] --> Library[Shader library] --> Runtime
```

| Concern | Owner |
| --- | --- |
| Creating shaders and pipelines on the GPU | [`rhi`](rhi.md#shaders-and-pipelines) |
| Graph domains, standard materials, skin cache, wind | [`render`](render.md) |
| Graph editor model | `graph` and editor plugins |
| Cooked delivery and streaming of materials | `asset` |

## Shader files

A shader consists of two files in `shaders/`. `tonemap_vs_ps.yaml` declares its interface and `tonemap_vs_ps.hlsl` contains its code.

**File names end in the stages they contain:** `_cs` for compute shaders, `_vs_ps` for vertex and pixel shaders. Includes have no ending.

```yaml
shader: tonemap_vs_ps

structs:
  Params:
    exposure: float
    white_point: float

constants: Params

bindings:
  set1:
    hdr: Texture2D<float4>

options:
  CURVE: [ACES, AGX]
  VIGNETTE: bool

passes:
  tonemap:
    vertex: fullscreen_vs
    pixel: tonemap_ps
    options: [CURVE, VIGNETTE]
    state: { cull: none, depth: disabled, blend: opaque }
```

```hlsl
#include "tonemap_vs_ps.generated.hlsl"
#include "fullscreen.hlsl"

float4 tonemap_ps(float4 position : SV_Position) : SV_Target {
    float3 color = hdr.Load(int3(position.xy, 0)).rgb * constants.exposure;
#if CURVE == CURVE_ACES
    color = tonemap_aces(color, constants.white_point);
#else
    color = tonemap_agx(color);
#endif
    return float4(color, 1.0f);
}
```

| Section | Contents |
| --- | --- |
| `include` | Other declaration files, for example for shared scene structs and the common set |
| `structs` | Data shared by C++ and HLSL |
| `constants` | The struct used as root constants, up to 128 bytes |
| `bindings` | Resources of sets 1 and 2 with their HLSL types. Order defines the slots |
| `options` | Named choices, either `bool` or a list of values |
| `passes` | Entry points per stage, options in use, exclusions and render state |

Included declarations contain structs and can declare `set1`, so many shaders share the [common set](render-geometry.md#common-set). A shader that includes such a set declares no own bindings in it. Writable textures also name their texel format, because the compiler would otherwise assume 32 bits per channel, for example `result: { type: RWTexture2D<float4>, format: rgba16f }`.

**A pass is one pipeline.** It names a vertex or mesh entry point with an optional pixel entry point, or one compute entry point. Declare all bindings in YAML. The tool rejects HLSL that declares its own.

Shared code uses plain `.hlsl` includes. The engine provides `bindless.hlsl` with the [global tables](rhi.md#bindless-textures) of set 0 and functions to sample them.

## Generated code

The tool generates the HLSL declarations and a C++ header from the same YAML, so both always match. Generation needs no DXC. Commit the results under the owning module's [`generated/`](build-system.md#07-generated-code-and-retail-isolation) directory, so the engine builds from a checkout alone.

```cpp
const shaders::tonemap_vs_ps::Set1 set{.hdr = hdr_view};
cmd.bind_resources(1, set.get_bindings());
cmd.set_root_constants(shaders::tonemap_vs_ps::Params{.exposure = 1.0f, .white_point = 4.0f});
```

| Generated C++ | Use |
| --- | --- |
| Structs | Shared data and root constants |
| `Set1`, `Set2` | One typed member per binding. Debug and Development check that all are set |
| `Options` | One member per option, with an enum for lists. Selects a [variant](#options-and-variants) |
| Pass identifiers and interface hash | Find passes and detect a library that does not match the C++ code |

Headers list structs, binding sets, options, passes and variant functions in this order, each under its own heading.

**Memory layout.** Structs have the same layout in C++ and HLSL. Compile with scalar layout and row-major matrices, following the [math conventions](math.md#conventions). HLSL vectors and matrices map to the matching math types. Use fixed-width numbers and `uint` instead of `bool`. Generated headers check size and offsets at compile time. Scalar layout requires the Vulkan feature `scalarBlockLayout`.

RDG declarations could later be [generated](rdg.md#scope-and-dependencies) from the same bindings.

## Options and variants

Each combination of the options of a pass is a variant and is compiled separately. All variants are known offline.

- A pass lists the options it uses. Other options do not multiply its variants.
- `exclude` lists combinations that are never used, and the tool skips them.
- More than 128 variants in a pass are an error. The pass can raise this limit with `max_variants`.
- In HLSL, a `bool` option is 0 or 1. A list option is compared with generated names such as `CURVE_ACES`.

Prefer root constants or material parameters with a branch when the difference is small. Use an option when it changes resources, removes much work or changes the pipeline.

## Render state

`state` fixes culling, depth, stencil, blending, topology and fill mode, so a pass is complete in one place. C++ supplies only the target formats. A pass with several uses can declare named `states` instead, such as `one_sided` and `two_sided`, and C++ selects one by name.

| Key | Values |
| --- | --- |
| `topology`, `fill`, `cull` | Names of the RHI in lower case, such as `triangle_list`, `wireframe` and `none` |
| `depth` | `disabled`, `read`, `write` or a map with `compare` and `write` |
| `depth_bias`, `stencil` | Maps with the members of the RHI |
| `blend` | `opaque`, `alpha`, `premultiplied`, `additive`, a map with factors and `write_mask`, or a list with one entry per target |

`make_pipeline_desc` combines the variant, state and formats into the [RHI descriptor](rhi.md#shaders-and-pipelines).

## Graph shaders

A **domain** defines what a graph may do.

| Domain | Shader | Generated functions |
| --- | --- | --- |
| [Material](render-materials.md) | Pixel | Surface properties. Never moves vertices |
| [VFX](render-vfx.md) | Compute | Spawn and update of one particle |
| [Screen effect](render-post.md#screen-effects) | Compute | New color of one pixel |
| [UI Shader](ui.md#custom-shaders) | Pixel | Widget color and alpha from UV, texture, tint, dimensions, time and parameters |

Cook each `.wguishader` graph into a shader library. The template owns glyph coverage, transforms, clipping, blending and depth state. Widget parameters can vary without recompiling.

| A domain defines | Example for Material |
| --- | --- |
| Allowed nodes | Math, texture sampling, interpolated vertex data |
| Inputs and outputs | Surface position and UV in, base color, normal and roughness out |
| Resources and parameters | Textures and numbers stored in the material buffer |
| Limits | Number of nodes and texture samples |
| Template shader and functions | The engine shader that calls `evaluate_material(input)` |

1. **Check.** Verify types, allowed nodes and limits. Report errors on the node.
2. **Lower.** Convert the graph into a simple ordered list of operations and remove unused ones.
3. **Emit.** Generate the HLSL functions of the domain and the parameter struct.
4. **Compose.** Compile the template shader with the generated file as an include. The template owns all entry points, bindings and passes.

Generated code consists only of these functions, so it cannot declare resources, add passes or change the pipeline. Graphs contain no loops and no HLSL, so they cannot hang the GPU. The [blur nodes](render-post.md#screen-effects) of screen effects have a fixed number of samples. They cannot define options either. Parameters are ordinary values, and branches on them happen at runtime.

A text language can be added later. It would produce the same list of operations.

### Materials

The [material design](render-materials.md) defines the domain. These rules apply to its shaders.

- A graph computes surface properties, mainly for the G-buffer pass. The engine supplies standard graphs such as character, skin, cloth, foliage and props. Most content consists of **instances that only override parameters**.
- Every graph needs its own pipeline and indirect draw. All instances of a graph share them. Use few graphs and many instances.
- Skinned, cloth and blendshape vertices are written to a buffer by a compute pass, the GPU skin cache. Later passes see ordinary static geometry, so these choices are options of the compute shader and never of materials.
- **Depth and shadow passes do not depend on graphs.** Their pipelines follow from [engine enums](render-geometry.md#draw-groups): opaque or cutout, one- or two-sided, foliage or not. The cutout texture and threshold are fixed material inputs outside the graph.
- Wind is an engine function in the vertex shader for the [foliage deformation](render-geometry.md#deformation).

## Compilation

DXC compiles HLSL to SPIR-V. It is too large to vendor, so developers who compile shaders install the Vulkan SDK. The DXC of the Windows SDK cannot produce SPIR-V.

- `shader_tools` loads DXC as a [dynamic library](platform.md#process-services) on first use. The search order is a configured path, then the Vulkan SDK. A missing or too old version is an error that names the required one.
- Building the engine needs neither DXC nor the Vulkan SDK. Building `shader_tools` needs only DXC's small interface headers, which are [vendored](../dependencies.md#core-integrations). A packaged editor can ship DXC beside it.
- Target Vulkan 1.3 and shader model 6.6. Treat warnings as errors in engine shaders.
- Compile variants in parallel, each on its own thread. A crash inside DXC ends the tool or editor. Move it to a separate process if that happens in practice.

| When | What |
| --- | --- |
| Build | An explicit CMake target compiles changed engine shaders |
| Cooking | Shaders and material graphs of the project |
| Editor | Changed graphs and shaders in background tasks |

**Cache.** Reuse a compiled variant if its key is unchanged. The key covers the source, all includes, options, compiler flags, target and exact DXC version. Start with a local folder and use the DDC once it exists. Deleting the cache is always safe.

## Shader library

A library is one versioned binary file with the extension `.wgshaders`. Engine shaders form one library. Each cooked material graph has its own.

| Part | Contents |
| --- | --- |
| Header | Format version, target and checksum |
| Index | Shader, pass and variant, interface hash and render states |
| Layouts | Bindings, root constant size and group size for the [RHI](rhi.md#shaders-and-pipelines) |
| Code | SPIR-V. Identical code is stored once |

`shader::ShaderLibrary` opens a library from bytes the caller has loaded and keeps. It validates them and copies nothing. `find_pass` takes the generated identifier of a pass and checks its interface hash. `find_variant` takes the pass and an option index and returns null if the variant does not exist. An open library never changes and can be read from any thread.

| Problem | Result |
| --- | --- |
| Damaged file | `CorruptData` |
| Unknown format version or interface hash that differs from the C++ code | `VersionMismatch`, naming the shader |
| Requested variant was excluded | Null. The caller treats it as an error |

Create all pipelines of a scene [while loading](rhi.md#shaders-and-pipelines).

## Editing and reloading

1. A change to a graph or HLSL file starts compilation in a background task. Newer changes replace waiting ones.
2. The previous version stays in use until the new library and its pipelines are ready.
3. The owner swaps the pipelines between frames and destroys the old ones.

Reload replaces code, variants and render states. A change to bindings or structs changes the interface hash. Regenerate and rebuild C++ in that case.

If compilation fails, keep the previous version and report the error. Without a previous version, show a visible error material. The editor compiles only the affected graph. Shipping contains neither reloading nor the tools.

## Errors and debugging

- Report errors with the original file and line, or with the graph and node. Line directives in composed code preserve this mapping.
- An HLSL error in generated code is an engine bug, because graphs are checked first. Report the node and keep the generated file.
- Debug and Development libraries contain names and source for RenderDoc. Shipping removes them.
- Optimize in every configuration. A pass can disable optimization with `optimize: false` while it is being debugged.
- The tool reports the number of variants and compile time per pass.

## Delivery

| Milestone | Scope |
| --- | --- |
| M05 | Declarations, generated code, DXC, options, library and `shader` module for the triangle |
| M06 | Material graphs, composition, cooking and DDC. Graphs can be written by hand as data |
| M09 | Graph editor, background compilation and reloading |

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| HLSL | Industry standard with mature tools and many examples | Slang offers modules and generics but is young and more than needed. GLSL is mainly used on mobile |
| Graphs for users | Content cannot break bindings, hang the GPU or depend on engine internals. Needs a generator and an editor | HLSL snippets are flexible but unsafe and hard to migrate |
| Declarations in YAML | No custom parser, and HLSL files keep normal editor support. Two files per shader | One custom file is nicer to read but needs a parser and editor support. Reading compiled code finds bindings only after compiling |
| Generate HLSL and C++ | Mismatches become compile errors. Generated files must be kept current | Shared headers with macros are hard to read and cannot generate binding code |
| Generated functions | Engine code keeps control of the shader. Domains can only do what the function offers | Pasting text at markers is flexible but errors spread into engine code |
| Explicit variants | Everything is compiled and known before running. Rarely used variants cost build time | Collecting variants while playing misses some. Compiling at runtime causes stalls |
| DXC from the Vulkan SDK | Nothing large to vendor or build. Installed versions can differ, so the version is part of the key | Vendoring LLVM-based sources slows every clean build. Prebuilt files in the repository are large |
| DXC as a library | Fast, with includes from memory. Shares the process with the editor | Starting `dxc` for each variant isolates crashes but needs temporary files and process support |
| Separate `shader` module | The triangle and tools need no `render` module | In `render`, samples depend on the renderer. In `rhi`, the device contract would know files and options |
| Scalar layout | C++ structs match without padding rules | Standard layouts need manual padding and cause silent errors |
| Render state in the declaration | A pass is complete and can be reloaded. Formats still come from code | State in C++ splits a pass across two places |

## References

- [HLSL in Vulkan](https://docs.vulkan.org/guide/latest/hlsl.html)
- [DXC SPIR-V support](https://github.com/microsoft/DirectXShaderCompiler/blob/main/docs/SPIR-V.rst)
- [Godot shading language](https://docs.godotengine.org/en/stable/tutorials/shaders/shader_reference/shading_language.html)
