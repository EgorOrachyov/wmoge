# Third-party dependencies

The [build design](design/build-system.md#05-third-party-dependencies) governs integration. These recommendations cover all direct folders in `deps/`. Keep identifies candidates for private adapters. Defer leaves a library inactive until a subsystem needs it. Replace flags a mismatch with the [runtime contract](engineering.md#runtime-contract). No removal is proposed.

Each pin is a Git tree prefix at WMOGE commit `02d167f21dedae8a928cda999c201b3e216e8cd0`. Use `git ls-tree 02d167f21dedae8a928cda999c201b3e216e8cd0:deps` for full IDs. Links identify upstream projects. Exact upstream commits and complete patch histories are unverified. Local adaptations include renamed LZ4, stb and TinyXML2 files and custom CMake entry points.

Tools and Editor exclude retail use. Other scopes identify potential runtime owners, subject to allocation budgets. Static suitability is a preliminary source review. Preserve applicable notices and check bundled components, patches and distribution terms before shipping. Unverified hooks require isolation and measurement.

| Folder / upstream | Tree | Decision | Purpose | License | Scope | Static | Allocation |
| --- | --- | --- | --- | --- | --- | --- | --- |
| [assimp](https://github.com/assimp/assimp) | `e2999d15a70d` | Defer | Mesh import | BSD-3-Clause + bundled | Tools | Review bundled codecs | Partial, internal STL |
| [audiofile](https://github.com/adamstark/AudioFile) | `85ea50bcc18a` | Defer | WAV import | MIT | Tools | Yes | STL storage |
| [base64](https://github.com/ReneNyffenegger/cpp-base64) | `68651a88665d` | Defer | Text encoding | zlib-style | Tools | Yes | STL strings |
| [compressonator](https://github.com/GPUOpen-Tools/compressonator) | `2d6fe5cd22c1` | Defer | Texture cooking | MIT SDK + mixed components | Tools | Review selected codecs | No common hook verified |
| [cxxopts](https://github.com/jarro2783/cxxopts) | `eb8c1eebfe23` | Defer | CLI parsing | MIT | Tools | Yes | STL and exception policy review |
| [dynalo](https://github.com/maddouri/dynalo) | `3eac39f99eea` | Replace | Plugin loading | MIT | Excluded | Yes | Throwing wrapper, prefer platform API |
| [filewatch](https://github.com/ThomasMonkman/filewatch) | `6280a46b8025` | Defer | Asset watches | MIT | Editor | Yes | STL and worker thread |
| [freetype](https://github.com/freetype/freetype) | `bf6b17828df8` | Keep | Font rasterization | FTL or GPL-2.0 | UI | FTL with credit | FT_Memory |
| [glfw](https://github.com/glfw/glfw) | `df7cc7475107` | Keep | Windows and input | Zlib | Platform | Yes | glfwInitAllocator |
| [glslang](https://github.com/KhronosGroup/glslang) | `5e93d9e106b0` | Keep | Shader compilation | BSD-style + file notices | Tools | Review selected sources | Internal pools |
| [imgui](https://github.com/ocornut/imgui) | `157a76828ac4` | Keep | Editor widgets | MIT + bundled notices | Editor | Yes with notices | SetAllocatorFunctions |
| [lua](https://github.com/walterschell/Lua) | `9869d08e90d6` | Defer | Lua 5.4.4 VM | MIT | Scripting plugin | Yes | lua_Alloc |
| [luabridge](https://github.com/vinniefalco/LuaBridge) | `2018b253875d` | Defer | Lua bindings | MIT | Scripting plugin | Yes | VM only, audit C++ allocations |
| [lz4](https://github.com/lz4/lz4) | `65cd0beb6a43` | Keep | Block codec 1.9.4 | BSD-2-Clause | Compression | Yes | Caller buffers or LZ4_USER_MEMORY_FUNCTIONS |
| [magicenum](https://github.com/Neargye/magic_enum) | `cd16e21cb251` | Approved | Enum names | MIT | Core | Yes | Private view conversion, avoid allocating helpers |
| [openalsoft](https://github.com/kcat/openal-soft) | `60552231b92e` | Defer | Spatial audio | LGPL v2 family | Audio plugin | Hold for relinking review | Internal allocations |
| [rapidyaml](https://github.com/biojppm/rapidyaml) | `a716a23203c9` | Keep | Descriptor parsing | MIT + c4core | Tools | Yes with notices | Callbacks |
| [robinhood](https://github.com/martinus/robin-hood-hashing) | `a314c5fd4d73` | Replace | Hash tables | MIT | Excluded | Yes | Direct heap use, growth conflicts with reserve contract |
| [sha256](https://github.com/System-Glitch/SHA256) | `93e089902591` | Defer | Content digests | MIT | Tools | Yes | Allocating result API |
| [stbimage](https://github.com/nothings/stb) | `52ab8e45ba5f` | Keep | Image decode, resize and write | MIT or public domain | Tools | Yes | STBI, STBIR and STBIW macros |
| [svector](https://github.com/martinus/svector) | `180fcd38c957` | Replace | Small vector | MIT | Excluded | Yes | Implicit growth conflicts with Array |
| [tinyxml2](https://github.com/leethomason/tinyxml2) | `d606911a6fbb` | Defer | XML import | Zlib | Tools | Yes | Internal pools |
| [vma](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | `af17f0eec48c` | Keep | GPU allocation | MIT | Vulkan plugin | Yes | VkAllocationCallbacks for host memory |
| [volk](https://github.com/zeux/volk) | `c4f73d278cc9` | Keep | Vulkan dispatch | MIT | Vulkan plugin | Yes | Loader-owned state |
| [whereami](https://github.com/gpakosz/whereami) | `ce60d24d7aed` | Defer | Executable location | MIT or WTFPL-2.0 | Platform | Yes | Caller buffer, audit scratch |
| [yamc](https://github.com/yohhoy/yamc) | `096efeac28ea` | Defer | Synchronization | MIT | Platform | Yes | Audit primitive and OS storage |
| [zlib](https://github.com/madler/zlib) | `36f91f2d2121` | Defer | Deflate streams | Zlib | Tools | Yes | zalloc and zfree |

## Core integrations

These are [Core design](design/core.md) decisions. Only `magicenum` is present in the audited tree among these four libraries. Pin and review new sources, licenses, static linkage, allocator behavior and SDK requirements before adoption. Record patches against the chosen upstream revision. The audit table above describes the existing vendor tree.

| Library | Decision | Integration contract |
| --- | --- | --- |
| [magic_enum](https://github.com/Neargye/magic_enum) | Approved private runtime use | Declare `StringView to_string(Enum)` alongside a supported enum. Implement in a translation unit using a static view and an unknown fallback. Use explicit mappings for sparse values, aliases or stable external names. Never persist reflected spelling |
| [unordered_dense](https://github.com/martinus/unordered_dense) | Preferred candidate pending evaluation | Vendor a full copy if adopted. Wrap behind `HashMap` and `HashSet`. Evaluate an `Array` adapter and WMOGE allocation for the separate index. Narrow reserve-path patches are acceptable. Propagate failures through both stores without exceptions, preserve the original table on failure and verify bounded insertion never allocates or rehashes |
| [{fmt}](https://github.com/fmtlib/fmt) | Preferred candidate pending evaluation | Wrap behind the bounded formatting API. Verify allocation-free operation for supported arguments and formats, including overflow, with exceptions disabled. Keep emergency output independent |
| [Tracy](https://github.com/wolfpld/tracy) | Approved direct macro wrapping | Public header exposure through `profile.hpp` is approved for profiling builds. Use `wmoge::deps::tracy`, on-demand collection and one client per process. Isolate and measure profiler memory and threading overhead |

Review any public template dependency required by the hash or formatting wrappers. Keep vendor types out of application-facing signatures and supply required headers to installed consumers. Approval of a candidate for evaluation does not establish that it meets the runtime contract.
