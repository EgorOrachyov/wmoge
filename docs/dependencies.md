# Third-party dependencies

The [build design](design/build-system.md#05-third-party-dependencies) governs integration. See [Core integrations](#core-integrations) for the new source pins and adapter contracts. The original audit follows. Keep identifies candidates for private adapters. Defer leaves a library inactive until a subsystem needs it. Replace flags a mismatch with the [runtime contract](engineering.md#runtime-contract). No removal is proposed.

Each pin in the original audit is a Git tree prefix at WMOGE commit `02d167f21dedae8a928cda999c201b3e216e8cd0`. Use `git ls-tree 02d167f21dedae8a928cda999c201b3e216e8cd0:deps` for full IDs. Links identify upstream projects. Exact upstream commits and complete patch histories are unverified. Local adaptations include renamed LZ4, stb and TinyXML2 files and custom CMake entry points.

Tools and Editor exclude retail use. Other scopes identify potential runtime owners, subject to allocation budgets. Static suitability is a preliminary source review. Preserve applicable notices and check bundled components, patches and distribution terms before shipping. Unverified hooks require isolation and measurement.

| Folder / upstream | Tree | Decision | Purpose | License | Scope | Static | Allocation |
| --- | --- | --- | --- | --- | --- | --- | --- |
| [assimp](https://github.com/assimp/assimp) | `e2999d15a70d` | Approved | Mesh import, readers for glTF, FBX and OBJ only | BSD-3-Clause + bundled | Tools | Review bundled codecs | Partial, internal STL |
| [audiofile](https://github.com/adamstark/AudioFile) | `85ea50bcc18a` | Replace | WAV import, replaced by [miniaudio](#audio) | MIT | Tools | Yes | STL storage |
| [base64](https://github.com/ReneNyffenegger/cpp-base64) | `68651a88665d` | Defer | Text encoding | zlib-style | Tools | Yes | STL strings |
| [compressonator](https://github.com/GPUOpen-Tools/compressonator) | `2d6fe5cd22c1` | Approved | Texture cooking, `cmp_core` only | MIT SDK + mixed components | Tools | Review selected codecs | No common hook verified |
| [cxxopts](https://github.com/jarro2783/cxxopts) | `eb8c1eebfe23` | Defer | CLI parsing | MIT | Tools | Yes | STL and exception policy review |
| [dynalo](https://github.com/maddouri/dynalo) | `3eac39f99eea` | Replace | Plugin loading | MIT | Excluded | Yes | Throwing wrapper, prefer platform API |
| [filewatch](https://github.com/ThomasMonkman/filewatch) | `6280a46b8025` | Defer | Asset watches | MIT | Editor | Yes | STL and worker thread |
| [freetype](https://github.com/freetype/freetype) | `bf6b17828df8` | Keep | TTF outlines and bitmap glyphs | FTL or GPL-2.0 | Font cooking only | FTL with credit | FT_Memory |
| [glfw](https://github.com/glfw/glfw) | `df7cc7475107` | Approved | Windows and input | Zlib | Platform | Yes | glfwInitAllocator |
| [DirectXShaderCompiler](https://github.com/microsoft/DirectXShaderCompiler) | Added below | Approved | HLSL to SPIR-V compilation | University of Illinois/NCSA | Tools | Loaded dynamically | Own allocations |
| [glslang](https://github.com/KhronosGroup/glslang) | `5e93d9e106b0` | Defer | Shader compilation, replaced by DXC | BSD-style + file notices | Tools | Review selected sources | Internal pools |
| [imgui](https://github.com/ocornut/imgui) | `157a76828ac4` | Keep | Editor widgets | MIT + bundled notices | Editor | Yes with notices | SetAllocatorFunctions |
| [lua](https://github.com/walterschell/Lua) | `9869d08e90d6` | Replace | Lua 5.4.4 VM, replaced by the own [script language](design/scripting.md) | MIT | Excluded | Yes | lua_Alloc |
| [luabridge](https://github.com/vinniefalco/LuaBridge) | `2018b253875d` | Replace | Lua bindings | MIT | Excluded | Yes | VM only, audit C++ allocations |
| [lz4](https://github.com/lz4/lz4) | `65cd0beb6a43` | Approved | Block codec 1.9.4 | BSD-2-Clause | Compression | Yes | Caller buffers or LZ4_USER_MEMORY_FUNCTIONS |
| [magicenum](https://github.com/Neargye/magic_enum) | `cd16e21cb251` | Approved | Enum names | MIT | Core | Yes | Private view conversion, avoid allocating helpers |
| [openalsoft](https://github.com/kcat/openal-soft) | `60552231b92e` | Replace | Spatial audio, replaced by [miniaudio](#audio) | LGPL v2 family | Audio plugin | Hold for relinking review | Internal allocations |
| [rapidyaml](https://github.com/biojppm/rapidyaml) | `a716a23203c9` | Approved | Descriptor parsing | MIT + c4core | Tools | Yes with notices | Callbacks |
| [robinhood](https://github.com/martinus/robin-hood-hashing) | `a314c5fd4d73` | Replace | Hash tables | MIT | Excluded | Yes | Direct heap use, growth conflicts with reserve contract |
| [sha256](https://github.com/System-Glitch/SHA256) | `93e089902591` | Defer | Content digests | MIT | Tools | Yes | Allocating result API |
| [stbimage](https://github.com/nothings/stb) | `52ab8e45ba5f` | Approved | Image decode for texture import. Resize and write stay unused | MIT or public domain | Tools | Yes | STBI, STBIR and STBIW macros |
| [svector](https://github.com/martinus/svector) | `180fcd38c957` | Replace | Small vector | MIT | Excluded | Yes | Implicit growth conflicts with Array |
| [tinyxml2](https://github.com/leethomason/tinyxml2) | `d606911a6fbb` | Defer | XML import | Zlib | Tools | Yes | Internal pools |
| [vma](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | `af17f0eec48c` | Keep | GPU allocation | MIT | Vulkan plugin | Yes | VkAllocationCallbacks for host memory |
| [volk](https://github.com/zeux/volk) | Replaced below | Keep | Vulkan dispatch | MIT | Vulkan plugin | Yes | Loader-owned state |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | Added below | Keep | Vulkan API declarations | Apache-2.0 or MIT | Vulkan plugin | Yes | None |
| [whereami](https://github.com/gpakosz/whereami) | `ce60d24d7aed` | Defer | Executable location | MIT or WTFPL-2.0 | Platform | Yes | Caller buffer, audit scratch |
| [yamc](https://github.com/yohhoy/yamc) | `096efeac28ea` | Defer | Synchronization | MIT | Platform | Yes | Audit primitive and OS storage |
| [zlib](https://github.com/madler/zlib) | `36f91f2d2121` | Defer | Deflate streams | Zlib | Tools | Yes | zalloc and zfree |

## Font processing

The [text design](design/text.md) uses vendored FreeType 2 offline. Plan for [HarfBuzz](https://github.com/harfbuzz/harfbuzz) behind a private runtime shaping adapter. Verify allocation behavior against the runtime budget. Evaluate [msdfgen](https://github.com/Chlumsky/msdfgen) for offline distance-field generation. Evaluate ICU for compiling locale rules offline only. HarfBuzz, msdfgen and ICU each require review and approval before integration.

## Asset import

`stb_image` from the existing `deps/stbimage` reads PNG, JPEG, TGA and HDR files in `texture_tools`. [MikkTSpace](https://github.com/mmikk/MikkTSpace) calculates [tangents](design/render-geometry.md#mesh) in `mesh_tools`. Both are used only by tools. `stb_image` checks neither the checksums of PNG files nor whether a file is cut off, so the adapter does both.

**Proposed for [#184](https://github.com/EgorOrachyov/wmoge/issues/184).** Link [meshoptimizer](https://github.com/zeux/meshoptimizer) privately and statically into `mesh_tools` to build [meshlets](design/render-geometry.md#meshlets) and compute their bounds and normal cones. The cooker writes engine-owned records. The loader and renderer consume them without linking the library or exposing its types in asset schemas or public headers.

The source revision is pending owner approval. Record the exact pin in [Core integrations](#core-integrations) and retain the upstream [MIT license](https://github.com/zeux/meshoptimizer/blob/master/LICENSE.md) with the sources when vendoring.

## Physics

The [physics design](design/physics.md) uses [Jolt Physics](https://github.com/jrouwe/JoltPhysics) under the MIT license, private to the plugin `physics_jolt` and its development part. The dependency is approved, starting from v5.7.0. Add the sources, their license and the exact pin with the implementation. Verify that all allocations go through its replaceable functions.

## Animation

The [animation design](design/animation.md) uses the [Animation Compression Library](https://github.com/nfrechette/acl) from v2.2.0 and the math library [RTM](https://github.com/nfrechette/rtm) that it needs. Both consist of headers under the MIT license and are approved. They are private to `animation` and `animation_tools`. Add the sources, their licenses and exact pins with the implementation.

## Audio

The [audio design](design/audio.md) uses two approved libraries. Add their sources, licenses and exact pins with the implementation, and remove `audiofile` and `openalsoft` from `deps/` then.

| Library | License | Use |
| --- | --- | --- |
| [miniaudio](https://github.com/mackron/miniaudio), from 0.11.26 | Public domain or MIT-0 | Device, mixing graph and filters in `audio_miniaudio`. Reads WAV and FLAC in `audio_tools` |
| [Opus](https://github.com/xiph/opus), from v1.5.2 | BSD-3-Clause | Decoding in `audio_miniaudio`, encoding in `audio_tools` |

[Steam Audio](https://github.com/ValveSoftware/steam-audio) under Apache-2.0 is a candidate for HRTF and needs approval first.

## Core integrations

The [Core design](design/core.md) separates dependency evaluation from the runtime wrappers. Configure these targets from local sources. Exclude upstream install rules. Only consuming targets pull in compiled libraries. WMOGE packages the client and headers for profiling-enabled configurations. Preserve the license in each vendor directory and bundled notices when distributing code.

| CMake target under `wmoge::deps::` | Source and pin | License | Build and visibility |
| --- | --- | --- | --- |
| `gtest_main` | [GoogleTest](https://github.com/google/googletest) bundled in `deps/assimp/contrib/gtest`, Git tree `6ff189be76008045823bf34de91719f8f04c605f` | [BSD-3-Clause](../deps/assimp/contrib/gtest/LICENSE) | Static, test executables only with `WG_BUILD_TESTS=ON`. Compile the existing sources directly without building Assimp or installing test artifacts |
| `magic_enum` | [magic_enum](https://github.com/Neargye/magic_enum) 0.8.2, existing `deps/magicenum` tree above | [MIT](../deps/magicenum/LICENSE) | Header-only, private enum conversion in implementation files |
| `unordered_dense` | [v5.5.0](https://github.com/martinus/unordered_dense/tree/c7c88e03668c376117887863051a49937fac1c74), `c7c88e03668c376117887863051a49937fac1c74` | [MIT](../deps/unordered_dense/LICENSE) | Header-only. Full upstream tree, local changes below |
| `fmt` | [12.2.1](https://github.com/fmtlib/fmt/tree/208219daff58f2a7438f6931cc2ddc358acf33ef), `208219daff58f2a7438f6931cc2ddc358acf33ef` | [MIT](../deps/fmt/LICENSE) | Static, PIC, C++20. Unmodified headers, sources, CMake support, README, change log and license |
| `glfw` | [GLFW](https://github.com/glfw/glfw) 3.4.0, existing `deps/glfw` tree above | [Zlib](../deps/glfw/LICENSE.md) | Static, PIC, C99. Private to the [Platform](design/platform.md#glfw-integration) window backend. Examples, tests, documentation and install rules are disabled |
| `tracy` | [v0.15.1](https://github.com/wolfpld/tracy/tree/460c346d4ffae20469ce628e102ba13aace947e7), `460c346d4ffae20469ce628e102ba13aace947e7` | [BSD-3-Clause](../deps/tracy/LICENSE) | Unmodified `public/` client tree, client CMake entry point, version and option helpers, package template and license |
| `xxhash` | [v0.8.4](https://github.com/Cyan4973/xxHash/tree/c87183a77d67f7d37e3d2d1b7eaac5e7c695e4f0), `c87183a77d67f7d37e3d2d1b7eaac5e7c695e4f0` | [BSD-2-Clause](../deps/xxhash/LICENSE) | Unmodified `xxhash.h` and license only. Header-only, private to the Core [checksum](design/core.md#checksums) source |
| `vulkan_headers` | [vulkan-sdk-1.4.370.0](https://github.com/KhronosGroup/Vulkan-Headers/tree/ca4ece43971296ea761ab4d80425b2bdc142db71), `ca4ece43971296ea761ab4d80425b2bdc142db71` | [Apache-2.0 or MIT](../deps/vulkan_headers/LICENSE.md) | Unmodified C headers, README and licenses. Header-only, private to the Vulkan plugin |
| `volk` | [vulkan-sdk-1.4.370.0](https://github.com/zeux/volk/tree/14a0f437cd0991f7615044b0664d2fc297e95363), `14a0f437cd0991f7615044b0664d2fc297e95363` | [MIT](../deps/volk/LICENSE.md) | Unmodified upstream tree. Static, PIC, private to the Vulkan plugin |
| `vma` | [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) 3.0.1, existing `deps/vma` tree above | [MIT](../deps/vma/LICENSE.txt) | Header-only. The Vulkan plugin compiles the implementation in one source file |
| `rapidyaml` | [rapidyaml](https://github.com/biojppm/rapidyaml) 0.5 with c4core, existing `deps/rapidyaml` tree above | [MIT](../deps/rapidyaml/LICENSE.txt) | Static, private to `shader_tools` and `serialization_tools`. They share one adapter in `engine/dev/yaml/`, which is compiled with exceptions because the error callback requires them |
| `assimp` | [Open Asset Import Library](https://github.com/assimp/assimp) 5.2.5, existing `deps/assimp` tree above | [BSD-3-Clause](../deps/assimp/LICENSE) | Static, private to `mesh_tools`. Only the readers for glTF, FBX and OBJ with the bundled zlib and the headers they need. Compiled with exceptions |
| `cmp_core` | [Compressonator](https://github.com/GPUOpen-Tools/compressonator), existing `deps/compressonator` tree above | [MIT](../deps/compressonator/license/corelicense.txt) | Static, private to `texture_tools`. Only the encoders for BC4 to BC7 |
| `stb_image` | [stb_image](https://github.com/nothings/stb) 2.27, existing `deps/stbimage` tree above | MIT or public domain, text at the end of the header | Header-only. One source file of `texture_tools` compiles the implementation, only for PNG, JPEG, TGA and HDR |
| `mikktspace` | [MikkTSpace](https://github.com/mmikk/MikkTSpace/tree/3e895b49d05ea07e4c2133156cfa94369e19e409), `3e895b49d05ea07e4c2133156cfa94369e19e409` | [Zlib](../deps/mikktspace/LICENSE), copied from the header | Unmodified `mikktspace.c` and `mikktspace.h`. Static, PIC, private to `mesh_tools` |
| `dxc` | [DirectXShaderCompiler v1.8.2505.1](https://github.com/microsoft/DirectXShaderCompiler/tree/b106a961d09221b3c5bdb37be45b679257da08b8), `b106a961d09221b3c5bdb37be45b679257da08b8` | [University of Illinois/NCSA](../deps/dxc/LICENSE.TXT) | Only the unmodified `dxcapi.h` and `WinAdapter.h`, private to `shader_tools`. The library is loaded from the Vulkan SDK |
| `fidelityfx` | [FidelityFX SDK v1.1.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/c6efa6bf7f2027b3ec94f28578bb5965eabb9e55), `c6efa6bf7f2027b3ec94f28578bb5965eabb9e55` | [MIT](../deps/fidelityfx/LICENSE.txt) | Only the unmodified HLSL headers of the FSR 3.1 upscaler and what they include, private to the plugin `fsr`. No library and no frame generation |

Keep `magic_enum` private. Return static views from explicit `to_string(Enum)` overloads with a fallback for unknown values. Use explicit mappings for sparse values, aliases or stable external names. Never persist reflected spelling.

The approved hash and formatting templates expose `unordered_dense` and `fmt` through the SDK. Link `wmoge::engine` to inherit their headers, definitions and linkage. The SDK includes both licenses. Tracy header exposure through `profile.hpp` is approved for profiling builds. The [on-demand client](development.md#cpu-profiling) follows `WG_BUILD_SHARED`. Use one client per process. Keep its bundled allocator and worker threads separate from engine accounting. WMOGE installs the client, public includes and license for instrumented configurations. Default Debug and Shipping consumers have no client dependency.

Only the [Vulkan plugin](design/rhi.md#implementation-and-lifetime) uses Vulkan-Headers, `volk` and VMA. Update Vulkan-Headers and `volk` together to the same SDK tag. Builds need no Vulkan SDK.

Compiling shaders needs DXC 1.7 or newer. Linux and macOS need 1.7.2212 or newer, because older versions have another binary interface. Mesh shaders need it on every platform.

DXC compiles [shaders](design/shaders.md#compilation) in tools only. Its sources are too large to vendor, so `shader_tools` loads the library from the installed Vulkan SDK. Vendoring its interface headers `dxcapi.h` and `WinAdapter.h` is approved. Add them with their license when implementing `shader_tools` and record the pin and the minimum DXC version here.

### Recoverable hash table reservation

The [vendor header](../deps/unordered_dense/include/ankerl/unordered_dense.h) adds `table::try_reserve(count)` alongside upstream `void reserve(count)`. The standard path still assumes allocation succeeds. For recoverable growth, supply custom value storage with failure-preserving `bool try_reserve(count)` and an index allocator whose rebind supports `try_allocate(group_count)` returning a pointer or null. Counts are elements of the rebound type. Check byte multiplication and respect its alignment. Use nonthrowing hashing and relocation.

The local `group_storage::try_resize` prepares a separate zeroed index before growing values. If either request fails, destroy the temporary index and leave the original addresses, capacity and entries intact. After both succeed, publish the index and rebuild it without allocating. The wrapper must enforce the logical limit before insertion. Prefer `try_emplace` for map duplicates. Upstream `emplace` can append a provisional value before detecting a duplicate. The only other local change exempts the tracked `subprojects/.clang-tidy` from the upstream ignore pattern.

### Evaluation boundaries

MSVC x64 probes used C++20 with exceptions and RTTI disabled in Debug, shared and static Development, and Shipping. These results cover the exercised operations only.

- **Hash tables.** A temporary value container and rebound allocator injected index and value failures independently. Lookups, storage identity and live allocation counts survived failure. Reserved insertion of 1,024 map entries and 256 set entries with colliding keys needed no further storage allocation. The [Core tests](../engine/runtime/core/tests/containers_test.cpp) exercise both failure points and bounded insertion through the WMOGE adapters.
- **Formatting.** The compiled library and its consumers use `FMT_USE_EXCEPTIONS=0` and `FMT_USE_LOCALE=0`. Bounded `fmt::format_to_n` into character buffers showed no `operator new` calls for the sampled integers, default floating-point output, booleans, text, views, large padding or truncated output. Check the returned full length and provide termination explicitly.
- **Known limitation.** Formatting `12.25` with `{:.2f}` triggered two `operator new` calls per invocation in MSVC Debug. The fixed-point path constructs digit grouping with standard strings even with locales disabled. The same probe observed zero in Development and Shipping. The [Core wrapper](../engine/runtime/core/include/wmoge/core/format.hpp) keeps the vendor sources unchanged and routes floating-point arguments through `std::to_chars` into stack storage. Use the wrapper for runtime formatting. It supports default output and `f`, `e` and `g` with decimal precision up to 32. Bounded output alone does not guarantee bounded internal storage. Other precisions, custom formatters and other toolchains require separate evaluation.
