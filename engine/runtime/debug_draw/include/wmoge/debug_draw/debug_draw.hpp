// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/export.hpp>
#include <wmoge/core/format.hpp>
#include <wmoge/core/memory/allocator.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/status.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/debug_draw/shapes.hpp>
#include <wmoge/math/geometry.hpp>

#include <atomic>
#include <utility>

namespace wmoge::debug_draw {

    struct DebugDrawDesc {
        u32 max_lines  = 65'536;
        u32 max_shapes = 16'384;
        u32 max_texts  = 1'024;
    };

    /** @brief System list of a world whose shapes are removed together. */
    enum class DrawList : u8 {
        Logic,
        Tick,
        Frame,
    };

#if WG_ENABLE_NON_RETAIL
    /**
     * @brief Shapes and text at positions in one world, for debugging. Does nothing before `reserve` and in Shipping.
     *
     * Shapes drawn by a system stay until its list runs again, or longer with a duration. Put calls into a condition
     * with a tweakable, so that Shipping also removes the calculations.
     *
     * @par Thread safety
     * Any number of frame jobs may draw at the same time, but no background tasks. Everything else needs exclusive
     * access. Systems declare ReadWorld<DebugDraw> for drawing and WriteWorld<DebugDraw> for reading the shapes.
     */
    class DebugDraw {
    public:
        static constexpr StringView NAME = "wmoge.debug_draw.DebugDraw";

        explicit DebugDraw(Allocator& allocator) noexcept
            : m_allocator(allocator) {}
        WG_ENGINE_API ~DebugDraw();

        DebugDraw(const DebugDraw&)            = delete;
        DebugDraw& operator=(const DebugDraw&) = delete;

        /** @brief Reserve all memory once. A world that is never rendered does not need it. */
        WG_ENGINE_API Status reserve(const DebugDrawDesc& desc = {}) noexcept;

        // Lines

        WG_ENGINE_API void line(const Vec3& start, const Vec3& end, const DrawStyle& style = {}) const noexcept;
        WG_ENGINE_API void arrow(const Vec3& start, const Vec3& end, const DrawStyle& style = {}) const noexcept;

        /** @brief Connect each point with the next one. */
        WG_ENGINE_API void polyline(Span<const Vec3> points, const DrawStyle& style = {}) const noexcept;

        /** @brief The normal needs no unit length. */
        WG_ENGINE_API void
        circle(const Vec3& center, const Vec3& normal, f32 radius, const DrawStyle& style = {}) const noexcept;

        // Shapes

        WG_ENGINE_API void box(const Aabb& box, const DrawStyle& style = {}) const noexcept;
        WG_ENGINE_API void
        box(const Affine3& transform, const Vec3& half_size, const DrawStyle& style = {}) const noexcept;
        WG_ENGINE_API void sphere(const Vec3& center, f32 radius, const DrawStyle& style = {}) const noexcept;

        /** @brief All points with a distance up to the radius from the line between both centers. */
        WG_ENGINE_API void
        capsule(const Vec3& start, const Vec3& end, f32 radius, const DrawStyle& style = {}) const noexcept;
        WG_ENGINE_API void
        cylinder(const Vec3& start, const Vec3& end, f32 radius, const DrawStyle& style = {}) const noexcept;

        /**
         * @brief Draw a cone from its tip. The angle in radians is the whole opening, below pi.
         * The direction needs no unit length.
         */
        WG_ENGINE_API void
        cone(const Vec3& tip, const Vec3& direction, f32 length, f32 angle, const DrawStyle& style = {}) const noexcept;

        /** @brief Draw what a camera sees, up to a distance along its center. Ignore a singular matrix. */
        WG_ENGINE_API void
        frustum(const Mat4& clip_from_world, f32 max_distance, const DrawStyle& style = {}) const noexcept;

        // Markers

        /** @brief Draw a ball with this diameter. */
        WG_ENGINE_API void point(const Vec3& position, f32 size, const DrawStyle& style = {}) const noexcept;

        /** @brief Draw x in red, y in green and z in blue, and ignore the color of the style. */
        WG_ENGINE_API void axes(const Affine3& transform, f32 size, const DrawStyle& style = {}) const noexcept;

        /** @brief Draw square cells around the origin in the plane y = 0 of the transform. */
        WG_ENGINE_API void
        grid(const Affine3& transform, f32 cell_size, u32 cell_count, const DrawStyle& style = {}) const noexcept;

        /** @brief Format and copy at once. Letters above 63 are cut off, and letters outside ASCII become '?'. */
        template<typename... Args>
        void text(const Vec3& position, FormatString<Args...> pattern, Args&&... args) const noexcept {
            text(position, DrawStyle(), pattern, std::forward<Args>(args)...);
        }

        template<typename... Args>
        void text(
            const Vec3&           position,
            const DrawStyle&      style,
            FormatString<Args...> pattern,
            Args&&... args
        ) const noexcept {
            if (m_texts.capacity) {
                char                     buffer[256];
                const Result<StringView> result = try_format_to(buffer, pattern, std::forward<Args>(args)...);
                add_text(position, result ? result.value() : StringView("(too long)"), style);
            }
        }

        // Lifetime, called by the owner of the world

        /**
         * @brief Remove shapes drawn before the last frame outside of lists, and those whose duration has ended.
         * Call it once at the start of a frame with the time of the world in seconds.
         */
        WG_ENGINE_API void begin_frame(f64 world_time) noexcept;

        /** @brief Remove the shapes of the previous run. Call it before each run, so also before each tick. */
        WG_ENGINE_API void begin_list(DrawList list) noexcept;

        /** @brief Call it after each run. */
        WG_ENGINE_API void end_list(DrawList list) noexcept;

        // Reading, valid until the next change

        [[nodiscard]] Span<const DebugLine> get_lines() const noexcept { return m_lines.get(); }
        [[nodiscard]] Span<const DebugShape> get_shapes() const noexcept { return m_shapes.get(); }
        [[nodiscard]] Span<const DebugText> get_texts() const noexcept { return m_texts.get(); }

        /** @brief Return how many lines, shapes and texts did not fit in the previous frame. */
        [[nodiscard]] u32 get_dropped_count() const noexcept { return m_previous_dropped_count; }

    private:
        enum class Group : u8 {
            Logic,
            Tick,
            Frame,
            ThisFrame, ///< Outside of lists. Removed at the start of the next frame.
            NextFrame, ///< After the lists. Drawn in the next frame and removed afterwards.
            Timed,     ///< Only the duration counts.
        };

        struct Lifetime {
            f32   duration = 0.0f; ///< Seconds left.
            Group group    = Group::ThisFrame;
        };

        /** @brief Fixed arrays in which any thread claims the next place. */
        template<typename T>
        struct Store {
            [[nodiscard]] Span<const T> get() const noexcept {
                const u32 claimed = count.load(std::memory_order_relaxed);
                return {items, claimed < capacity ? claimed : capacity};
            }

            T*                       items     = nullptr;
            Lifetime*                lifetimes = nullptr;
            u32                      capacity  = 0;
            mutable std::atomic<u32> count     = 0; ///< Exceeds the capacity by the number of dropped items.
        };

        template<typename T>
        [[nodiscard]] Status reserve(Store<T>& store, u32 capacity) noexcept;
        template<typename T>
        void add(const Store<T>& store, const T& item, f32 duration) const noexcept;
        template<typename T, typename Function>
        void update(Store<T>& store, Function&& should_keep) noexcept;
        template<typename Function>
        void update_all(Function&& should_keep) noexcept;

        void add_line(const Vec3& start, const Vec3& end, const DrawStyle& style) const noexcept;
        void
        add_shape(ShapeKind kind, const Affine3& transform, const DrawStyle& style, f32 taper = 1.0f) const noexcept;
        WG_ENGINE_API void add_text(const Vec3& position, StringView text, const DrawStyle& style) const noexcept;

    private:
        Allocator&        m_allocator;
        Store<DebugLine>  m_lines;
        Store<DebugShape> m_shapes;
        Store<DebugText>  m_texts;
        f64               m_time                   = 0.0; ///< Of the world at the start of the frame.
        u32               m_dropped_count          = 0;
        u32               m_previous_dropped_count = 0;
        Group             m_group                  = Group::NextFrame; ///< Of new shapes.
    };
#else
    /** @brief Empty in Shipping, so that systems need no guards. */
    class DebugDraw {
    public:
        static constexpr StringView NAME = "wmoge.debug_draw.DebugDraw";

        void line(const Vec3&, const Vec3&, const DrawStyle& = {}) const noexcept {}
        void arrow(const Vec3&, const Vec3&, const DrawStyle& = {}) const noexcept {}
        void polyline(Span<const Vec3>, const DrawStyle& = {}) const noexcept {}
        void circle(const Vec3&, const Vec3&, f32, const DrawStyle& = {}) const noexcept {}
        void box(const Aabb&, const DrawStyle& = {}) const noexcept {}
        void box(const Affine3&, const Vec3&, const DrawStyle& = {}) const noexcept {}
        void sphere(const Vec3&, f32, const DrawStyle& = {}) const noexcept {}
        void capsule(const Vec3&, const Vec3&, f32, const DrawStyle& = {}) const noexcept {}
        void cylinder(const Vec3&, const Vec3&, f32, const DrawStyle& = {}) const noexcept {}
        void cone(const Vec3&, const Vec3&, f32, f32, const DrawStyle& = {}) const noexcept {}
        void frustum(const Mat4&, f32, const DrawStyle& = {}) const noexcept {}
        void point(const Vec3&, f32, const DrawStyle& = {}) const noexcept {}
        void axes(const Affine3&, f32, const DrawStyle& = {}) const noexcept {}
        void grid(const Affine3&, f32, u32, const DrawStyle& = {}) const noexcept {}

        template<typename... Args>
        void text(const Vec3&, FormatString<Args...>, Args&&...) const noexcept {}
        template<typename... Args>
        void text(const Vec3&, const DrawStyle&, FormatString<Args...>, Args&&...) const noexcept {}
    };
#endif

} // namespace wmoge::debug_draw
