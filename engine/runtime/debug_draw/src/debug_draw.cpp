// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/debug_draw/debug_draw.hpp>

#include <type_traits>

#if WG_ENABLE_NON_RETAIL

    #include <wmoge/core/assert.hpp>
    #include <wmoge/core/execution_context.hpp>
    #include <wmoge/core/try.hpp>

    #include <algorithm>
    #include <cmath>
    #include <memory>

namespace wmoge::debug_draw {

    namespace {

        /** @brief Rotate the z axis into a unit direction. The other axes are arbitrary. */
        [[nodiscard]] Mat3 rotate_z_to(const Vec3& direction) noexcept {
            const Vec3 other = std::abs(direction.y) < 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
            const Vec3 x     = math::normalize(math::cross(other, direction));
            const Vec3 y     = math::cross(direction, x);
            return math::transpose(Mat3(x, y, direction));
        }

        [[nodiscard]] Affine3
        make_transform(const Mat3& rotation, const Vec3& scale, const Vec3& translation) noexcept {
            return {
                Mat3(rotation.rows[0] * scale, rotation.rows[1] * scale, rotation.rows[2] * scale),
                translation,
            };
        }

        /** @brief Shapes with several parts have no common center from which pixels could be measured. */
        void check_no_pixel_size([[maybe_unused]] const DrawStyle& style) noexcept {
            WG_ASSERT(!style.is_pixel_size, "Only lines, axes and single shapes can have a size in pixels");
        }

    } // namespace

    DebugDraw::~DebugDraw() {
        m_allocator.deallocate(m_lines.items);
        m_allocator.deallocate(m_shapes.items);
        m_allocator.deallocate(m_texts.items);
    }

    Status DebugDraw::reserve(const DebugDrawDesc& desc) noexcept {
        WG_VERIFY(!m_lines.items && !m_shapes.items && !m_texts.items, "Reserve debug draw only once");
        WG_TRY(reserve(m_lines, desc.max_lines));
        WG_TRY(reserve(m_shapes, desc.max_shapes));
        return reserve(m_texts, desc.max_texts);
    }

    template<typename T>
    Status DebugDraw::reserve(Store<T>& store, u32 capacity) noexcept {
        static_assert(std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>);
        static_assert(alignof(T) >= alignof(Lifetime));
        if (!capacity) {
            return StatusCode::Ok;
        }

        // Pages stay untouched until shapes use them.
        const usize size = usize{capacity} * (sizeof(T) + sizeof(Lifetime));
        void* const data = m_allocator.try_allocate(size, alignof(T), WG_ALLOC_META("debug draw"));
        if (!data) {
            return StatusCode::OutOfMemory;
        }

        store.items     = static_cast<T*>(data);
        store.lifetimes = reinterpret_cast<Lifetime*>(static_cast<byte*>(data) + usize{capacity} * sizeof(T));
        store.capacity  = capacity;
        return StatusCode::Ok;
    }

    template<typename T>
    void DebugDraw::add(const Store<T>& store, const T& item, f32 duration) const noexcept {
        WG_ASSERT(
            get_execution_context().allow_frame_data,
            "A background task must not draw. Return the result and draw it in a system"
        );
        if (!store.capacity) {
            return;
        }

        // Dependencies between jobs make the content visible to the readers.
        const u32 index = store.count.fetch_add(1, std::memory_order_relaxed);
        if (index < store.capacity) {
            std::construct_at(store.items + index, item);
            std::construct_at(store.lifetimes + index, Lifetime{.duration = duration, .group = m_group});
        }
    }

    void DebugDraw::add_line(const Vec3& start, const Vec3& end, const DrawStyle& style) const noexcept {
        add(m_lines,
            {
                .start         = start,
                .end           = end,
                .color         = style.color,
                .width         = style.width,
                .depth         = style.depth,
                .is_pixel_size = style.is_pixel_size,
            },
            style.duration);
    }

    void
    DebugDraw::add_shape(ShapeKind kind, const Affine3& transform, const DrawStyle& style, f32 taper) const noexcept {
        add(m_shapes,
            {
                .world_from_shape = transform,
                .color            = style.color,
                .width            = style.width,
                .taper            = taper,
                .kind             = kind,
                .depth            = style.depth,
                .is_filled        = style.fill,
                .is_pixel_size    = style.is_pixel_size,
            },
            style.duration);
    }

    void DebugDraw::add_text(const Vec3& position, StringView text, const DrawStyle& style) const noexcept {
        DebugText item{.position = position, .color = style.color, .depth = style.depth, .text = {}};
        for (const char c : text) {
            if ((static_cast<u8>(c) & 0xC0) == 0x80) {
                continue; // Later bytes of a letter outside ASCII.
            }

            if (!item.text.try_push_back(c >= ' ' && c <= '~' ? c : '?')) {
                break;
            }
        }

        add(m_texts, item, style.duration);
    }

    // Lines

    void DebugDraw::line(const Vec3& start, const Vec3& end, const DrawStyle& style) const noexcept {
        add_line(start, end, style);
    }

    void DebugDraw::arrow(const Vec3& start, const Vec3& end, const DrawStyle& style) const noexcept {
        constexpr f32 HEAD_LENGTH = 0.2f; // Relative to the arrow.
        constexpr f32 HEAD_WIDTH  = 0.08f;
        check_no_pixel_size(style);
        add_line(start, end, style);
        const Vec3 offset    = end - start;
        const f32  length    = math::length(offset);
        const auto direction = math::try_normalize(offset);
        if (!direction) {
            return;
        }

        const Mat3 columns = math::transpose(rotate_z_to(*direction));
        const Vec3 base    = end - offset * HEAD_LENGTH;
        const Vec3 x       = columns.rows[0] * (length * HEAD_WIDTH);
        const Vec3 y       = columns.rows[1] * (length * HEAD_WIDTH);
        for (const Vec3& corner : {base + x, base - x, base + y, base - y}) {
            add_line(end, corner, style);
        }
    }

    void DebugDraw::polyline(Span<const Vec3> points, const DrawStyle& style) const noexcept {
        check_no_pixel_size(style);
        for (usize i = 1; i < points.size(); ++i) {
            add_line(points[i - 1], points[i], style);
        }
    }

    void DebugDraw::circle(const Vec3& center, const Vec3& normal, f32 radius, const DrawStyle& style) const noexcept {
        if (const auto direction = math::try_normalize(normal)) {
            add_shape(ShapeKind::Circle, make_transform(rotate_z_to(*direction), Vec3(radius), center), style);
        }
    }

    // Shapes

    void DebugDraw::box(const Aabb& box, const DrawStyle& style) const noexcept {
        if (!box.is_empty()) {
            const Vec3 center = (box.min + box.max) * 0.5f;
            add_shape(ShapeKind::Box, make_transform(Mat3(), (box.max - box.min) * 0.5f, center), style);
        }
    }

    void DebugDraw::box(const Affine3& transform, const Vec3& half_size, const DrawStyle& style) const noexcept {
        add_shape(ShapeKind::Box, transform * make_transform(Mat3(), half_size, {}), style);
    }

    void DebugDraw::sphere(const Vec3& center, f32 radius, const DrawStyle& style) const noexcept {
        add_shape(ShapeKind::Sphere, make_transform(Mat3(), Vec3(radius), center), style);
    }

    void DebugDraw::capsule(const Vec3& start, const Vec3& end, f32 radius, const DrawStyle& style) const noexcept {
        const auto direction = math::try_normalize(end - start);
        if (!direction) {
            sphere(start, radius, style);
            return;
        }

        check_no_pixel_size(style);
        cylinder(start, end, radius, style);
        const Vec3 scale(radius);
        add_shape(ShapeKind::Hemisphere, make_transform(rotate_z_to(-*direction), scale, start), style);
        add_shape(ShapeKind::Hemisphere, make_transform(rotate_z_to(*direction), scale, end), style);
    }

    void DebugDraw::cylinder(const Vec3& start, const Vec3& end, f32 radius, const DrawStyle& style) const noexcept {
        const Vec3 offset = end - start;
        if (const auto direction = math::try_normalize(offset)) {
            const Vec3 scale(radius, radius, math::length(offset) * 0.5f);
            const Vec3 center = (start + end) * 0.5f;
            add_shape(ShapeKind::Cylinder, make_transform(rotate_z_to(*direction), scale, center), style);
        }
    }

    void DebugDraw::cone(
        const Vec3&      tip,
        const Vec3&      direction,
        f32              length,
        f32              angle,
        const DrawStyle& style
    ) const noexcept {
        if (const auto axis = math::try_normalize(direction)) {
            const f32  half_length = length * 0.5f;
            const f32  radius      = length * std::tan(angle * 0.5f);
            const Vec3 scale(radius, radius, half_length);
            const Vec3 center = tip + *axis * half_length;
            add_shape(ShapeKind::Cylinder, make_transform(rotate_z_to(*axis), scale, center), style, 0.0f);
        }
    }

    void DebugDraw::frustum(const Mat4& clip_from_world, f32 max_distance, const DrawStyle& style) const noexcept {
        const auto world_from_clip = math::try_inverse(clip_from_world);
        if (!world_from_clip) {
            return;
        }

        // Depth is one at the near distance and zero at the far distance, which can be infinite.
        const auto unproject = [&](f32 x, f32 y, f32 depth) {
            const Vec4 point = *world_from_clip * Vec4(x, y, depth, 1.0f);
            return point.xyz() / point.w;
        };
        const Vec4 far_point  = *world_from_clip * Vec4(0.0f, 0.0f, 0.0f, 1.0f);
        const Vec4 depth_axis = *world_from_clip * Vec4(0.0f, 0.0f, 1.0f, 0.0f);

        // Along the center, distance(depth) = extent * (1 - depth) / (far.w + depth * axis.w).
        const f32 extent = math::length(far_point.xyz() * depth_axis.w - depth_axis.xyz() * far_point.w)
                           / (far_point.w + depth_axis.w);
        const f32 end_depth =
            std::clamp((extent - max_distance * far_point.w) / (extent + max_distance * depth_axis.w), 0.0f, 1.0f);

        const Vec3 near_center = unproject(0.0f, 0.0f, 1.0f);
        const Vec3 near_x      = unproject(1.0f, 0.0f, 1.0f) - near_center;
        const Vec3 far_center  = unproject(0.0f, 0.0f, end_depth);
        const Vec3 far_x       = unproject(1.0f, 0.0f, end_depth) - far_center;
        const Vec3 far_y       = unproject(0.0f, 1.0f, end_depth) - far_center;
        const Mat3 columns(far_x, far_y, (far_center - near_center) * 0.5f);
        const f32  taper = math::length(near_x) / math::length(far_x);
        add_shape(ShapeKind::Box, Affine3(math::transpose(columns), (near_center + far_center) * 0.5f), style, taper);
    }

    // Markers

    void DebugDraw::point(const Vec3& position, f32 size, const DrawStyle& style) const noexcept {
        DrawStyle filled = style;
        filled.fill      = true;
        sphere(position, size * 0.5f, filled);
    }

    void DebugDraw::axes(const Affine3& transform, f32 size, const DrawStyle& style) const noexcept {
        constexpr ColorSrgb8 COLORS[] = {{255, 64, 64, 255}, {64, 255, 64, 255}, {64, 128, 255, 255}};
        const Vec3           origin   = transform.get_translation();
        const Mat3           columns  = math::transpose(transform.get_linear());
        for (usize i = 0; i < 3; ++i) {
            DrawStyle colored = style;
            colored.color     = COLORS[i];
            add_line(origin, origin + math::normalize_or(columns.rows[i], Vec3()) * size, colored);
        }
    }

    void
    DebugDraw::grid(const Affine3& transform, f32 cell_size, u32 cell_count, const DrawStyle& style) const noexcept {
        check_no_pixel_size(style);
        const f32 half_size = cell_size * static_cast<f32>(cell_count) * 0.5f;
        for (u32 i = 0; cell_count && i <= cell_count; ++i) {
            const f32  offset   = static_cast<f32>(i) * cell_size - half_size;
            const auto to_world = [&](f32 x, f32 z) { return math::transform_point(transform, {x, 0.0f, z}); };
            add_line(to_world(offset, -half_size), to_world(offset, half_size), style);
            add_line(to_world(-half_size, offset), to_world(half_size, offset), style);
        }
    }

    // Lifetime

    template<typename T, typename Function>
    void DebugDraw::update(Store<T>& store, Function&& should_keep) noexcept {
        const u32 claimed = store.count.load(std::memory_order_relaxed);
        const u32 count   = std::min(claimed, store.capacity);
        u32       kept    = 0;
        for (u32 i = 0; i < count; ++i) {
            if (should_keep(store.lifetimes[i])) {
                if (kept != i) {
                    store.items[kept]     = store.items[i];
                    store.lifetimes[kept] = store.lifetimes[i];
                }

                ++kept;
            }
        }

        m_dropped_count += claimed - count;
        store.count.store(kept, std::memory_order_relaxed);
    }

    template<typename Function>
    void DebugDraw::update_all(Function&& should_keep) noexcept {
        update(m_lines, should_keep);
        update(m_shapes, should_keep);
        update(m_texts, should_keep);
    }

    void DebugDraw::begin_frame(f64 world_time) noexcept {
        const f32 elapsed = static_cast<f32>(world_time - m_time);
        m_time            = world_time;
        update_all([&](Lifetime& lifetime) {
            lifetime.duration -= elapsed;
            switch (lifetime.group) {
                case Group::ThisFrame:
                case Group::Timed:
                    lifetime.group = Group::Timed;
                    return lifetime.duration > 0.0f;
                case Group::NextFrame:
                    lifetime.group = Group::ThisFrame;
                    return true;
                default:
                    return true;
            }
        });
        m_previous_dropped_count = m_dropped_count;
        m_dropped_count          = 0;
        m_group                  = Group::ThisFrame;
    }

    void DebugDraw::begin_list(DrawList list) noexcept {
        const Group group = static_cast<Group>(list);
        update_all([&](Lifetime& lifetime) {
            if (lifetime.group != group) {
                return true;
            }

            lifetime.group = Group::Timed;
            return lifetime.duration > 0.0f;
        });
        m_group = group;
    }

    void DebugDraw::end_list(DrawList list) noexcept {
        m_group = list == DrawList::Frame ? Group::NextFrame : Group::ThisFrame;
    }

} // namespace wmoge::debug_draw

#else

static_assert(std::is_empty_v<wmoge::debug_draw::DebugDraw>);

#endif
