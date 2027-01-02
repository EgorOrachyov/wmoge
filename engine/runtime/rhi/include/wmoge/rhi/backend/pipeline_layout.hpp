// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/types.hpp>
#include <wmoge/rhi/shader.hpp>

#include <algorithm>
#include <array>

namespace wmoge::rhi::backend {

    /** @brief Declared slots of one descriptor set. */
    struct SetLayout {
        std::array<BindingType, MAX_BINDINGS> types{};
        u32                                   slots = 0; ///< Bit mask.

        constexpr bool operator==(const SetLayout&) const noexcept = default;
    };

    /** @brief Combined interface of all shaders of a pipeline. */
    struct PipelineLayout {
        std::array<SetLayout, RESOURCE_SET_COUNT> sets{}; ///< Starting with FIRST_RESOURCE_SET.
        u32                                       root_constant_size = 0;

        /** @brief Return false if a slot is already declared with another type. */
        [[nodiscard]] bool merge(const PipelineLayout& other) noexcept {
            root_constant_size = std::max(root_constant_size, other.root_constant_size);
            for (u32 set = 0; set < RESOURCE_SET_COUNT; ++set) {
                SetLayout&       target = sets[set];
                const SetLayout& source = other.sets[set];
                for (u32 slot = 0; slot < MAX_BINDINGS; ++slot) {
                    const u32 bit = 1u << slot;
                    if ((source.slots & bit) == 0) {
                        continue;
                    }

                    if ((target.slots & bit) != 0 && target.types[slot] != source.types[slot]) {
                        return false;
                    }

                    target.types[slot] = source.types[slot];
                }

                target.slots |= source.slots;
            }

            return true;
        }
    };

    /** @brief Requires a layout that passed validation. */
    [[nodiscard]] inline PipelineLayout make_layout(const ShaderLayout& layout) noexcept {
        PipelineLayout result;
        result.root_constant_size = layout.root_constant_size;
        for (const ShaderBinding& binding : layout.bindings) {
            SetLayout& set = result.sets[binding.set - FIRST_RESOURCE_SET];
            set.slots |= 1u << binding.slot;
            set.types[binding.slot] = binding.type;
        }

        return result;
    }

} // namespace wmoge::rhi::backend
