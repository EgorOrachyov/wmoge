// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/config.hpp>
#include <wmoge/core/fixed_string.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/debug_name.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/resources.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/rhi/swapchain.hpp>

#include <algorithm>
#include <array>

namespace wmoge::rhi {

    /** @brief Shortened copy of a debug name for leak reports. */
    class NullName {
    public:
        NullName() noexcept = default;

        explicit NullName([[maybe_unused]] DebugName name) noexcept {
#if WG_ENABLE_NON_RETAIL
            usize size = std::min(name.view().size(), m_text.capacity());
            while (size != 0 && size < name.view().size() && (static_cast<u8>(name.view()[size]) & 0xC0) == 0x80) {
                --size;
            }

            m_text.assign(name.view().substr(0, size));
#endif
        }

        [[nodiscard]] StringView view() const noexcept {
#if WG_ENABLE_NON_RETAIL
            return m_text;
#else
            return "unnamed";
#endif
        }

    private:
#if WG_ENABLE_NON_RETAIL
        FixedString<47> m_text;
#endif
    };

    struct NullBuffer {
        NullName           name;
        u64                size = 0;
        Flags<BufferUsage> usage;
        MemoryKind         memory = MemoryKind::GpuOnly;
        byte*              data   = nullptr;
    };

    struct NullTexture {
        NullName          name;
        TextureDesc       desc; ///< Without its name.
        u64               size = 0;
        TextureViewHandle default_view;
        TextureViewHandle first_view; ///< Most recent view of the list.
        bool              is_swapchain = false;
    };

    struct NullTextureView {
        TextureHandle     texture;
        TextureType       type = TextureType::Texture2D;
        TextureRange      range;
        u32               sampled_index = 0;
        TextureViewHandle previous;
        TextureViewHandle next;
    };

    struct NullSampler {
        NullName name;
        u32      index = 0;
    };

    /** @brief Declared slots of one descriptor set. */
    struct NullSetLayout {
        std::array<BindingType, MAX_BINDINGS> types{};
        u32                                   slots = 0; ///< Bit mask.

        constexpr bool operator==(const NullSetLayout&) const noexcept = default;
    };

    /** @brief Combined interface of all shaders of a pipeline. */
    struct NullLayout {
        std::array<NullSetLayout, RESOURCE_SET_COUNT> sets{}; ///< Starting with FIRST_RESOURCE_SET.
        u32                                           root_constant_size = 0;

        /** @brief Return false if a slot is already declared with another type. */
        [[nodiscard]] bool merge(const NullLayout& other) noexcept {
            root_constant_size = std::max(root_constant_size, other.root_constant_size);
            for (u32 set = 0; set < RESOURCE_SET_COUNT; ++set) {
                NullSetLayout&       target = sets[set];
                const NullSetLayout& source = other.sets[set];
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

    struct NullShader {
        NullName    name;
        ShaderStage stage = ShaderStage::Vertex;
        NullLayout  layout;
    };

    struct NullPipeline {
        NullName                              name;
        NullLayout                            layout;
        std::array<Format, MAX_COLOR_TARGETS> color_formats{};
        u32                                   color_count  = 0;
        Format                                depth_format = Format::Undefined;
        bool                                  writes_depth = false;
        bool                                  is_mesh      = false; ///< Uses a mesh instead of a vertex shader.
    };

    struct NullSwapchain {
        NullName      name;
        SwapchainInfo info;
        TextureHandle image;
        bool          is_acquired = false;
        bool          is_rendered = false; ///< Named by a submission after acquisition.
    };

} // namespace wmoge::rhi
