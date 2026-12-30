# Math

[Architecture](../architecture.md#runtime-layers) · [Core](core.md) · [C++ style](../coding-style.md) · [Build system](build-system.md)

**Status** — Approved design. See [decisions](#decisions).

## Scope and dependencies

`math` is one L0 runtime module under `engine/code/runtime/math/` and depends only on `core`. It owns spatial conventions, value types, basic geometry, color values, random numbers and SIMD. Public headers live flat under `include/wmoge/math/`.

Place value types such as `Vec3` and `Transform` in `wmoge`, functions in `wmoge::math` and vector registers in `wmoge::simd`. Values own no storage. No math operation allocates, logs, locks or reads mutable global state.

Leave these responsibilities to their consumers.

| Concern | Owner |
| --- | --- |
| Scene hierarchy and dirty propagation | `world`, `simulation` |
| BVH, broad phase, rigid bodies and shape casts | `physics` or the consuming system |
| Skinning, pose blending and curves | `animation` |
| Vertex packing, half precision and shader math | `render` and its asset processors |
| Field mapping and serialization | `schema`, `serialization` |

## Conventions

These rules apply to CPU code, cooked data, shaders and plugins. Convert other conventions at the boundary, in importers and backend adapters.

| Topic | Convention |
| --- | --- |
| World axes | Right-handed. +X right, +Y up, −Z forward |
| Units | Meters, seconds, kilograms, radians. Convert degrees only in authoring and UI |
| Rotation | Counterclockwise when the axis points at the viewer |
| Vectors and matrices | Column vectors, `M * v`. In `A * B`, `B` applies first |
| Matrix storage | Row-major. Each row is contiguous and translation occupies the last column |
| Quaternions | Hamilton product, stored `x, y, z, w`. In `a * b`, `b` applies first |
| View space | Camera at the origin looking along −Z with +Y up |
| Clip space | +Y up, depth from 0 to 1, **reversed** so the near plane maps to 1 |
| Front faces | Counterclockwise winding |

Name transforms by destination and source, such as `world_from_local`. Adjacent names then cancel in `clip_from_view * view_from_world * world_from_local`.

**Backends.** Vulkan clip space points +Y down. Its RHI backend compensates with a negative viewport height, so projections and shaders stay identical across backends. Clear depth to 0 and compare with greater or greater-equal. Prefer floating-point depth formats.

**Shaders.** Declare shared matrices `row_major` and multiply them by column vectors. An `Affine3` corresponds to `row_major float3x4` in HLSL and a `row_major mat4x3` in GLSL, which names columns first. Follow the [CPU/GPU layout validation rules](../coding-style.md#data-layout-and-binary-contracts).

**Import.** glTF shares the handedness, units and up axis, but its assets face +Z. Importers define any reorientation so that authored fronts face −Z.

**World precision.** Use `f32` world coordinates. Adjacent values are just under 1 mm apart between 8 and 16 km from the origin. Large open worlds are [outside the initial scope](../engineering.md#priorities). Use `Vec3d` for tools and accumulations that need it. Camera-relative rendering belongs to the renderer design.

## Value types

| Header | Type | Bytes | Contents and default |
| --- | --- | --- | --- |
| `vec.hpp` | `Vec2`, `Vec3`, `Vec4` | 8, 12, 16 | Named `f32` components, zero |
| `mat.hpp` | `Mat3`, `Mat4` | 36, 64 | Row vectors, identity |
| `affine.hpp` | `Affine3` | 48 | Three `Vec4` rows with an implicit last row of `0, 0, 0, 1`, identity |
| `quat.hpp` | `Quat` | 16 | `x, y, z, w`, identity |
| `transform.hpp` | `Transform` | 40 | `translation`, `rotation`, `scale`, identity |

`Vec<T, N>` supports N from 2 to 4 for `f32`, `f64`, `i32` and `u32`. Aliases add the suffix `d`, `i` or `u`, as in `Vec3d`. Matrices, quaternions and transforms use `f32` only. Add other dimensions or precisions for actual consumers.

- Keep every type trivially copyable, trivially destructible and standard layout with natural alignment and no padding. Check sizes and offsets at compile time.
- Expose components as public fields without unions or swizzle proxies. A single-scalar constructor is explicit and fills every component. Conversions between element types are explicit.
- `operator[]` selects a component or row and enforces its range in every build. Prefer named fields in hot code.
- Vector arithmetic is component-wise, including `Vec * Vec`. Matrix, affine and quaternion products follow the conventions above.
- `==` compares members exactly. Provide no ordering. Specialize Core `Hash<K>` for integer vectors only.
- Make operations `constexpr` unless they need roots or trigonometry.

Use standard scalar functions and `std::numbers` directly. `scalar.hpp` adds only `to_radians`, `to_degrees`, `saturate`, `lerp`, `inverse_lerp`, `remap`, `smoothstep` and `is_near`.

## Operations

```cpp
const Affine3 world_from_local = world_from_parent * math::to_affine(local);
const Vec3    world_position   = math::transform_point(world_from_local, position);

const Optional<Vec3> direction = math::try_normalize(target - origin);
if (!direction) {
    return;
}
```

| Family | Functions |
| --- | --- |
| Vectors | `dot`, `cross`, `length`, `length_squared`, `distance`, `normalize`, `lerp`, `min`, `max`, `clamp`, `abs`, `reflect` |
| Matrices | `transpose`, `determinant`, `inverse`, `transform_point`, `transform_vector`, `normal_matrix` |
| Rotations | `from_axis_angle`, `from_euler`, `to_euler`, `to_mat3`, `to_quat`, `look_rotation`, `rotate`, `conjugate`, `nlerp`, `slerp` |
| Transforms | `to_affine`, `inverse_rigid`, `try_decompose`, `interpolate` |
| Projections in `projection.hpp` | `perspective`, `perspective_infinite`, `orthographic` |

- **Degenerate input.** `normalize` and `inverse` require valid input and assert it. `try_normalize` and `try_inverse` return `Optional`, which is empty when the squared length or determinant is zero, subnormal or not finite. `normalize_or` takes a fallback. When assertions are disabled, violations may produce non-finite values but never invalid memory access.
- **Tolerances.** Pass a tolerance to `is_near` at each call. There is no global epsilon. Use `is_same_rotation` for quaternions because `q` and `-q` represent the same rotation.
- **Quaternions.** Rotation functions expect unit quaternions and assert this. Callers renormalize after accumulating products. Interpolation takes the shortest path.
- **Euler angles.** `EulerAngles` holds `pitch`, `yaw` and `roll` about X, Y and Z. Compose `Ry * Rx * Rz`. Use them for authoring and input. Store and interpolate rotations as quaternions.
- **Views.** `look_rotation(forward, up)` maps −Z to `forward`. Derive `view_from_world` with `inverse_rigid` from an unscaled camera transform.

### Transforms and hierarchies

`Transform` describes a local placement with non-uniform scale. It applies scale, then rotation, then translation. Compose hierarchies as `Affine3`, because a rotated child of a non-uniformly scaled parent can contain shear. `Transform` therefore has no product or inverse. Convert it first.

`try_decompose` recovers a `Transform` for tools such as reparenting. It fails for singular input or shear beyond the caller's tolerance. Report mirroring as a negative X scale.

`normal_matrix` returns the cofactor matrix multiplied by the determinant sign. Normalize transformed normals. Mirrored transforms reverse triangle winding, which the renderer must handle.

### Projections

For vertical field of view θ, aspect ratio `a` and near distance `n`, use `f = 1 / tan(θ / 2)`. The infinite projection is the default for perspective cameras. It never culls by distance, so the renderer must define draw distances and any clustering range explicitly. Use the finite forms for bounded views such as shadow maps.

```text
perspective_infinite         perspective, far distance r
f/a  0   0   0               f/a  0   0          0
0    f   0   0               0    f   0          0
0    0   0   n               0    0   n/(r - n)  n*r/(r - n)
0    0  -1   0               0    0  -1          0
```

Orthographic depth is `(z + r) / (r - n)` for view-space `z`. Require `0 < n < r` for perspective, `n < r` for orthographic and a positive extent.

## Geometry

`geometry.hpp` defines the shapes and `intersection.hpp` the queries.

| Type | Representation |
| --- | --- |
| `Aabb` | `min` and `max`. Default is empty, with `min` at +∞ and `max` at −∞, so merging needs no special case |
| `Sphere` | `center` and nonnegative `radius` |
| `Plane` | Unit `normal` and `distance`. Signed distance is `dot(normal, p) + distance` |
| `Ray` | `origin` and unit `direction` |
| `Frustum` | Six planes with inward normals, extracted from a clip matrix |

Provide merging, containment and transformation of bounds, overlap among boxes and spheres, and ray queries against planes, boxes, spheres and triangles. Ray queries return `Optional<f32>` with the nearest nonnegative distance. Touching boundaries count as overlap. A ray starting inside a box or sphere returns zero.

Transforming an `Aabb` returns the enclosing box, which can grow. An empty box stays empty. Frustum tests are conservative and can accept shapes outside near a corner. An infinite projection yields a far plane with a zero normal and positive distance, which accepts everything. Skip its normalization.

## Color

`color.hpp` defines two values. `Color` holds linear `f32` RGBA with Rec. 709 primaries and straight alpha. `ColorSrgb8` holds four `u8` values with sRGB-encoded RGB and linear alpha. Convert explicitly with `to_linear` and `to_srgb8`, which clamps to the representable range. Blend and light in linear space. Leave wide gamut, tone mapping and display output to the renderer. `rhi` cannot depend on `math`, so its descriptors take clear colors as four `f32` values.

## Random numbers

`random.hpp` defines `Random`, a 16-byte PCG32 (XSH-RR 64/32) generator with reference seeding from an explicit `u64` seed and `u64` stream. There is no global generator or implicit time seed. It is unsuitable for security.

| Operation | Contract |
| --- | --- |
| `Random(seed, stream)` | Reference PCG32 seeding |
| `Random::from_index(seed, index)` | Independent-looking sequence per index, with `u64` arguments mixed as below |
| `next_u32()` | Uniform over all values |
| `next_u32(bound)` | Uniform in `[0, bound)` without modulo bias. Requires a positive bound |
| `next_f32()` | Uniform in `[0, 1)` from the upper 24 bits |
| `next_f32(min, max)` | Scaled value. Rounding may return `max` |

Each instance has one user at a time. For parallel work, call `from_index` with a stable entity or chunk index, never a worker index, so scheduling cannot change results. Avoid passing neighboring values directly as seeds or streams, because the resulting sequences can be correlated. Integer sequences are identical on all platforms.

**Index mixing.** Let `mix(x)` be one SplitMix64 output for state `x`, including its initial increment. Compute `s = mix(mix(seed) ^ index)` and construct `Random(s, mix(s))`. For a fixed seed, distinct indices always give distinct `s`.

Treat both algorithms as a versioned contract for procedural content. Defer noise and other distributions.

## SIMD

Keep ordinary values packed and scalar, and let the compiler vectorize simple code. Use SIMD explicitly in kernels that process many elements.

```mermaid
flowchart TD
    Consumers[Engine systems] --> Batch[batch.hpp kernels]
    Consumers --> Values[Packed value types]
    Consumers -->|specialized kernels| Simd[simd.hpp]
    Batch --> Values
    Batch -->|private use| Simd
    Simd --> SSE2
    Simd --> NEON
    Simd --> Scalar[Scalar reference]
```

**Registers.** `simd.hpp` provides `F32x4`, `I32x4`, `U32x4` and `Mask4` with loads, stores, arithmetic, comparison, selection, bit operations, square root and lane reduction. Distinguish aligned from unaligned access by name. `mul_add` may or may not fuse. Provide only operations with a consumer.

- Select SSE2 on x64 and NEON on ARM64 through [`WG_HAS_*`](core.md#environment-and-values). Keep each backend in its own `.inl` file. This header is the only public one that exposes native intrinsics. Value type headers never include it.
- The CMake option `WG_ENABLE_SIMD` defaults to `ON` and generates the switch in `config.hpp`. `OFF` selects the scalar backend for comparison and debugging. Apply it to the entire build and propagate it through the SDK, because it changes inline definitions.
- Use registers as locals and kernel parameters. Never place them in components, cooked data, GPU data or interfaces between binaries.
- Defer eight-lane types and AVX2. They need runtime dispatch and measured benefit.

**Batches.** `batch.hpp` starts with `transform_points`, `transform_aabbs` and `multiply` for arrays of `Affine3`. Implement these in source files and export them through `WG_ENGINE_API`. Take spans, require equal lengths and enforce this in every build. Accept packed, unaligned input. Input and output may be the same range but must not partially overlap. Callers split work across jobs.

Keep domain kernels with their owner. Culling and [GPU skinning](render-geometry.md#deformation) belong to `render` and pose evaluation to `animation`, each with [field-wise data](../coding-style.md#data-layout-and-binary-contracts) suited to its access pattern.

## Numerical behavior

Follow the [precise floating-point policy](build-system.md#04-compiler-policies-and-configurations). The same binary, inputs and code path produce the same results. Results may differ between platforms, compilers and SIMD backends because of standard library trigonometry and fused operations. Exact cross-platform simulation is not a goal.

NaN and infinity follow IEEE 754 and are never silently corrected. Validate external values at load time. Signed integer overflow and division by zero are programming errors, as for scalars.

All functions are safe to call concurrently on independent data. Readers of shared values follow ordinary synchronization rules.

## Decisions

| Choice | Rationale and consequences | Alternatives |
| --- | --- | --- |
| Right-handed, Y up, −Z forward | Same as legacy and close to glTF. Z-up tools need import conversion | Z up suits ground-plane streaming but separates world and view axes. Left-handed adds a flip for most sources |
| Column vectors, row-major storage | Papers read directly and `Affine3` uploads as 48 bytes without a transpose. Shaders must declare the layout | Column-major storage complicates compact affine data. Row vectors reverse common notation |
| First-party four-lane SIMD | Small surface with no dependency. WMOGE maintains the intrinsics | xsimd offers more functions and widths at the cost of a template-heavy dependency. Scalar only postpones data layout work |
| Non-uniform scale, `Affine3` hierarchies | Correct shear and flexible authoring. World matrices take 48 bytes and cannot always convert back | Uniform scale composes exactly but limits authoring. Lossy composition distorts rotated children |
| Reversed depth, infinite far plane, +Y up clip space | Even depth precision, no far-plane tuning and one projection for all backends. Requires matching clear and compare state and explicit draw distances | A finite far plane culls by distance but needs tuning per camera. Conventional depth loses distant precision. Per-backend projections spread API differences into shared code |
| `f32` world coordinates | Compact and matches GPU data. Limits practical world size | `f64` positions enlarge transforms and need conversions throughout. Region-relative positions complicate every cross-region query |
| PCG32 with mixed index seeding | Compact state, reproducible and simple to partition | Counter-based generators suit GPU work but cost more per number. xoshiro128++ has no selectable streams. Standard distributions vary between implementations |
| Color values in `math` | `ui`, `render` and `schema` share one type without new dependencies. RHI takes plain floats | Letting `rhi` use `math` widens low-level coupling. Placing color in `render` hides it from `ui` and `schema` |

## References

- [PCG, a family of better random number generators](https://www.pcg-random.org/)
- [SplitMix64 reference implementation](https://prng.di.unimi.it/splitmix64.c)
- [Depth precision visualized](https://developer.nvidia.com/content/depth-precision-visualized)
- [glTF 2.0 coordinate system and units](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#coordinate-system-and-units)
- [SIMD evaluation request](https://github.com/EgorOrachyov/wmoge/issues/58)
