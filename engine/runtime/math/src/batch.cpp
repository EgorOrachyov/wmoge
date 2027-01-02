// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/math/batch.hpp>

#include <wmoge/math/simd.hpp>

namespace wmoge::math {

    namespace {

        using simd::F32x4;

        struct Columns {
            explicit Columns(const Affine3& m) noexcept
                : x(F32x4::set(m.rows[0].x, m.rows[1].x, m.rows[2].x, 0.0f)),
                  y(F32x4::set(m.rows[0].y, m.rows[1].y, m.rows[2].y, 0.0f)),
                  z(F32x4::set(m.rows[0].z, m.rows[1].z, m.rows[2].z, 0.0f)),
                  translation(F32x4::set(m.rows[0].w, m.rows[1].w, m.rows[2].w, 0.0f)) {}

            F32x4 x;
            F32x4 y;
            F32x4 z;
            F32x4 translation;
        };

        template<typename T>
        [[maybe_unused]] bool is_same_or_disjoint(Span<const T> input, Span<T> output) noexcept {
            const auto first  = reinterpret_cast<uptr>(input.data());
            const auto second = reinterpret_cast<uptr>(output.data());
            return first == second || first + input.size_bytes() <= second || second + output.size_bytes() <= first;
        }

    } // namespace

    void transform_points(const Affine3& m, Span<const Vec3> points, Span<Vec3> out_points) noexcept {
        WG_VERIFY(points.size() == out_points.size());
        WG_ASSERT(is_same_or_disjoint(points, out_points));
        const Columns columns(m);
        for (usize i = 0; i < points.size(); ++i) {
            const Vec3 point  = points[i];
            F32x4      result = simd::mul_add(columns.z, F32x4::splat(point.z), columns.translation);
            result            = simd::mul_add(columns.y, F32x4::splat(point.y), result);
            result            = simd::mul_add(columns.x, F32x4::splat(point.x), result);
            result.store3(&out_points[i].x);
        }
    }

    void transform_aabbs(const Affine3& m, Span<const Aabb> boxes, Span<Aabb> out_boxes) noexcept {
        WG_VERIFY(boxes.size() == out_boxes.size());
        WG_ASSERT(is_same_or_disjoint(boxes, out_boxes));
        const Columns columns(m);
        const F32x4   empty_min = F32x4::splat(Aabb{}.min.x);
        const F32x4   empty_max = F32x4::splat(Aabb{}.max.x);
        for (usize i = 0; i < boxes.size(); ++i) {
            const Aabb  box = boxes[i];
            const F32x4 x0  = columns.x * F32x4::splat(box.min.x);
            const F32x4 x1  = columns.x * F32x4::splat(box.max.x);
            const F32x4 y0  = columns.y * F32x4::splat(box.min.y);
            const F32x4 y1  = columns.y * F32x4::splat(box.max.y);
            const F32x4 z0  = columns.z * F32x4::splat(box.min.z);
            const F32x4 z1  = columns.z * F32x4::splat(box.max.z);

            F32x4 low  = simd::min(x0, x1) + simd::min(y0, y1) + simd::min(z0, z1) + columns.translation;
            F32x4 high = simd::max(x0, x1) + simd::max(y0, y1) + simd::max(z0, z1) + columns.translation;
            if (box.is_empty()) {
                low  = empty_min;
                high = empty_max;
            }

            low.store3(&out_boxes[i].min.x);
            high.store3(&out_boxes[i].max.x);
        }
    }

    void multiply(Span<const Affine3> lhs, Span<const Affine3> rhs, Span<Affine3> out_products) noexcept {
        WG_VERIFY(lhs.size() == rhs.size() && lhs.size() == out_products.size());
        WG_ASSERT(is_same_or_disjoint(lhs, out_products) && is_same_or_disjoint(rhs, out_products));
        for (usize i = 0; i < lhs.size(); ++i) {
            const F32x4 x = F32x4::load_unaligned(&rhs[i].rows[0].x);
            const F32x4 y = F32x4::load_unaligned(&rhs[i].rows[1].x);
            const F32x4 z = F32x4::load_unaligned(&rhs[i].rows[2].x);
            for (usize row = 0; row < 3; ++row) {
                const Vec4 left   = lhs[i].rows[row];
                F32x4      result = F32x4::set(0.0f, 0.0f, 0.0f, left.w);
                result            = simd::mul_add(z, F32x4::splat(left.z), result);
                result            = simd::mul_add(y, F32x4::splat(left.y), result);
                result            = simd::mul_add(x, F32x4::splat(left.x), result);
                result.store_unaligned(&out_products[i].rows[row].x);
            }
        }
    }

} // namespace wmoge::math
