// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/shader/shader_library.hpp>

#include "log_internal.hpp"

#include <wmoge/core/assert.hpp>
#include <wmoge/core/checksum.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace wmoge::shader {

    namespace {

        constexpr u32   SPIRV_MAGIC       = 0x0723'0203;
        constexpr usize SPIRV_HEADER_SIZE = 20;

        /** @brief Bytes from here on are covered by the checksum. */
        constexpr usize CHECKSUM_START = offsetof(format::Header, checksum) + sizeof(u64);

        [[nodiscard]] bool contains(format::Section section, format::Range range) noexcept {
            return range.first <= section.count && range.count <= section.count - range.first;
        }

        template<typename E>
        [[nodiscard]] bool is_known(E value, E last) noexcept {
            return static_cast<u8>(value) <= static_cast<u8>(last);
        }

        /** @brief Check the stored byte, because other values than 0 and 1 are not valid as bool. */
        [[nodiscard]] bool is_valid_bool(const bool& value) noexcept {
            return *reinterpret_cast<const u8*>(&value) <= 1;
        }

        [[nodiscard]] bool is_valid(const rhi::StencilFaceState& face) noexcept {
            constexpr rhi::StencilOp LAST = rhi::StencilOp::DecrementAndWrap;
            return is_known(face.fail, LAST) && is_known(face.depth_fail, LAST) && is_known(face.pass, LAST)
                   && is_known(face.compare, rhi::CompareOp::Always);
        }

        [[nodiscard]] bool is_valid(const rhi::BlendState& blend) noexcept {
            constexpr rhi::BlendFactor LAST = rhi::BlendFactor::OneMinusDestinationAlpha;
            return is_valid_bool(blend.is_enabled) && is_known(blend.source_color, LAST)
                   && is_known(blend.destination_color, LAST) && is_known(blend.source_alpha, LAST)
                   && is_known(blend.destination_alpha, LAST) && is_known(blend.color_op, rhi::BlendOp::Max)
                   && is_known(blend.alpha_op, rhi::BlendOp::Max);
        }

        [[nodiscard]] bool is_valid(const format::State& state) noexcept {
            const rhi::DepthStencilState& depth = state.depth_stencil;
            return is_known(state.topology, rhi::Topology::PointList)
                   && is_known(state.fill_mode, rhi::FillMode::Wireframe)
                   && is_known(state.cull_mode, rhi::CullMode::Back) && is_valid_bool(depth.tests_depth)
                   && is_valid_bool(depth.writes_depth) && is_valid_bool(depth.tests_stencil)
                   && is_known(depth.depth_compare, rhi::CompareOp::Always) && is_valid(depth.front)
                   && is_valid(depth.back) && std::isfinite(state.depth_bias.constant)
                   && std::isfinite(state.depth_bias.slope) && std::isfinite(state.depth_bias.clamp);
        }

        [[nodiscard]] bool is_known_stage(rhi::ShaderStage stage) noexcept {
            switch (stage) {
                case rhi::ShaderStage::Vertex:
                case rhi::ShaderStage::Pixel:
                case rhi::ShaderStage::Compute:
                case rhi::ShaderStage::Mesh:
                    return true;
            }

            return false;
        }

    } // namespace

    Result<ShaderLibrary> ShaderLibrary::open(Span<const byte> bytes) noexcept {
        if (reinterpret_cast<uptr>(bytes.data()) % format::ALIGNMENT != 0) {
            WG_LOG_ERROR(LOG_SHADER, "A shader library needs memory aligned to {} bytes", format::ALIGNMENT);
            return StatusCode::InvalidArgument;
        }

        const ShaderLibrary library(bytes);
        if (bytes.size() < sizeof(format::Header) || library.get_header().magic != format::MAGIC) {
            WG_LOG_ERROR(LOG_SHADER, "The file is not a shader library");
            return StatusCode::CorruptData;
        }

        const format::Header& header = library.get_header();
        if (header.version != format::VERSION || header.target != format::Target::Spirv) {
            WG_LOG_ERROR(LOG_SHADER, "Unknown shader library version {}", header.version);
            return StatusCode::VersionMismatch;
        }

        const bool is_intact =
            header.file_size == bytes.size() && header.checksum == compute_checksum(bytes.subspan(CHECKSUM_START))
            && library.has_valid_sections() && library.has_valid_shaders() && library.has_valid_passes()
            && library.has_valid_stages() && library.has_valid_states();
        if (!is_intact) {
            WG_LOG_ERROR(LOG_SHADER, "The shader library is damaged");
            return StatusCode::CorruptData;
        }

        return library;
    }

    Result<const format::Pass*> ShaderLibrary::find_pass(const PassId& id) const noexcept {
        const Span<const format::Shader> shaders = get_table<format::Shader>(get_header().shaders);

        const auto shader = std::lower_bound(
            shaders.begin(),
            shaders.end(),
            id.shader,
            [this](const format::Shader& record, StringView name) { return get_text(record.name) < name; }
        );
        if (shader == shaders.end() || get_text(shader->name) != id.shader) {
            return StatusCode::NotFound;
        }

        if (shader->interface_hash != id.interface_hash) {
            WG_LOG_ERROR(LOG_SHADER, "Shader '{}' does not match the C++ code. Rebuild both", id.shader);
            return StatusCode::VersionMismatch;
        }

        for (const format::Pass& pass : get_records<format::Pass>(get_header().passes, shader->passes)) {
            if (get_text(pass.name) == id.pass) {
                return &pass;
            }
        }

        return StatusCode::NotFound;
    }

    const format::Variant* ShaderLibrary::find_variant(const format::Pass& pass, u32 option_index) const noexcept {
        if (option_index >= pass.variants.count) {
            return nullptr;
        }

        const auto variants = get_records<format::Variant>(get_header().variants, pass.variants);
        return variants[option_index].stages.count > 0 ? &variants[option_index] : nullptr;
    }

    bool ShaderLibrary::has_stage(const format::Variant& variant, rhi::ShaderStage stage) const noexcept {
        return find_stage(variant, stage) != nullptr;
    }

    rhi::ShaderDesc
    ShaderLibrary::get_shader_desc(const format::Variant& variant, rhi::ShaderStage stage) const noexcept {
        const format::Stage* const record = find_stage(variant, stage);
        WG_VERIFY(record != nullptr, "The variant does not have this stage");
        const format::Header& header = get_header();
        const format::Pass&   pass   = get_table<format::Pass>(header.passes)[variant.pass];
        const format::Shader& shader = get_table<format::Shader>(header.shaders)[pass.shader];
        return {
            .name        = get_text(pass.name),
            .stage       = stage,
            .entry_point = get_text(record->entry_point),
            .code        = get_records<byte>(header.code, record->code),
            .layout      = {
                .bindings           = get_records<rhi::ShaderBinding>(header.bindings, shader.bindings),
                .root_constant_size = shader.root_constant_size,
                .group_size         = {record->group_size[0], record->group_size[1], record->group_size[2]},
            },
        };
    }

    Result<rhi::GraphicsPipelineDesc> ShaderLibrary::make_pipeline_desc(
        const GraphicsPipelineInfo& info,
        Span<rhi::ColorTargetDesc>  target_storage
    ) const noexcept {
        WG_VERIFY(info.variant != nullptr, "A pipeline needs a variant");
        const format::Header& header = get_header();
        const format::Pass&   pass   = get_table<format::Pass>(header.passes)[info.variant->pass];
        const auto            states = get_records<format::State>(header.states, pass.states);
        const auto            state  = std::find_if(states.begin(), states.end(), [&](const format::State& candidate) {
            return get_text(candidate.name) == info.state;
        });
        if (state == states.end()) {
            WG_LOG_ERROR(LOG_SHADER, "Pass '{}' has no state '{}'", get_text(pass.name), info.state);
            return StatusCode::NotFound;
        }

        const auto  targets      = get_records<format::ColorTarget>(header.targets, state->targets);
        const usize target_count = info.color_formats.size();
        if (target_count > target_storage.size() || (targets.size() != 1 && targets.size() != target_count)) {
            WG_LOG_ERROR(LOG_SHADER, "Pass '{}' does not fit {} color targets", get_text(pass.name), target_count);
            return StatusCode::InvalidArgument;
        }

        for (usize i = 0; i < target_count; ++i) {
            const format::ColorTarget& target = targets[targets.size() == 1 ? 0 : i];
            target_storage[i]                 = {.format = info.color_formats[i], .blend = target.blend};
            target_storage[i].write_mask      = Flags<rhi::ColorMask>::from_bits(target.write_mask);
        }

        return rhi::GraphicsPipelineDesc{
            .name          = get_text(pass.name),
            .vertex_shader = info.vertex_shader,
            .mesh_shader   = info.mesh_shader,
            .pixel_shader  = info.pixel_shader,
            .color_targets = target_storage.first(target_count),
            .depth_format  = info.depth_format,
            .topology      = state->topology,
            .fill_mode     = state->fill_mode,
            .cull_mode     = state->cull_mode,
            .depth_bias    = state->depth_bias,
            .depth_stencil = state->depth_stencil,
        };
    }

    StringView ShaderLibrary::get_name(const format::Pass& pass) const noexcept {
        return get_text(pass.name);
    }

    const format::Header& ShaderLibrary::get_header() const noexcept {
        return *reinterpret_cast<const format::Header*>(m_bytes.data());
    }

    StringView ShaderLibrary::get_text(format::Range range) const noexcept {
        const char* const text = reinterpret_cast<const char*>(m_bytes.data() + get_header().text.offset);
        return {text + range.first, range.count};
    }

    template<typename T>
    Span<const T> ShaderLibrary::get_table(format::Section section) const noexcept {
        return {reinterpret_cast<const T*>(m_bytes.data() + section.offset), section.count};
    }

    template<typename T>
    Span<const T> ShaderLibrary::get_records(format::Section section, format::Range range) const noexcept {
        return get_table<T>(section).subspan(range.first, range.count);
    }

    const format::Stage*
    ShaderLibrary::find_stage(const format::Variant& variant, rhi::ShaderStage stage) const noexcept {
        for (const format::Stage& record : get_records<format::Stage>(get_header().stages, variant.stages)) {
            if (record.stage == stage) {
                return &record;
            }
        }

        return nullptr;
    }

    bool ShaderLibrary::has_valid_sections() const noexcept {
        const format::Header& header = get_header();
        const auto            fits   = [this](format::Section section, usize element_size) {
            return section.offset % format::ALIGNMENT == 0 && section.offset >= sizeof(format::Header)
                   && section.offset <= m_bytes.size()
                   && section.count <= (m_bytes.size() - section.offset) / element_size;
        };
        return fits(header.shaders, sizeof(format::Shader)) && fits(header.passes, sizeof(format::Pass))
               && fits(header.variants, sizeof(format::Variant)) && fits(header.stages, sizeof(format::Stage))
               && fits(header.states, sizeof(format::State)) && fits(header.targets, sizeof(format::ColorTarget))
               && fits(header.bindings, sizeof(rhi::ShaderBinding)) && fits(header.text, 1) && fits(header.code, 1);
    }

    bool ShaderLibrary::has_valid_shaders() const noexcept {
        const format::Header&            header  = get_header();
        const Span<const format::Shader> shaders = get_table<format::Shader>(header.shaders);
        for (usize i = 0; i < shaders.size(); ++i) {
            const format::Shader& shader = shaders[i];
            if (!contains(header.text, shader.name) || !contains(header.passes, shader.passes)
                || !contains(header.bindings, shader.bindings)
                || shader.root_constant_size > rhi::MAX_ROOT_CONSTANT_SIZE || shader.root_constant_size % 4 != 0) {
                return false;
            }

            if (i > 0 && get_text(shaders[i - 1].name) >= get_text(shader.name)) {
                return false;
            }

            for (const format::Pass& pass : get_records<format::Pass>(header.passes, shader.passes)) {
                if (pass.shader != i) {
                    return false;
                }
            }
        }

        const auto bindings = get_table<rhi::ShaderBinding>(header.bindings);
        return std::all_of(bindings.begin(), bindings.end(), [](const rhi::ShaderBinding& binding) {
            return binding.set >= rhi::FIRST_RESOURCE_SET
                   && binding.set < rhi::FIRST_RESOURCE_SET + rhi::RESOURCE_SET_COUNT
                   && binding.slot < rhi::MAX_BINDINGS && is_known(binding.type, rhi::BindingType::Sampler);
        });
    }

    bool ShaderLibrary::has_valid_passes() const noexcept {
        const format::Header&          header = get_header();
        const Span<const format::Pass> passes = get_table<format::Pass>(header.passes);
        for (usize i = 0; i < passes.size(); ++i) {
            const format::Pass& pass = passes[i];
            if (pass.shader >= header.shaders.count || !contains(header.text, pass.name)
                || !contains(header.variants, pass.variants) || !contains(header.states, pass.states)) {
                return false;
            }

            for (const format::Variant& variant : get_records<format::Variant>(header.variants, pass.variants)) {
                if (variant.pass != i || !contains(header.stages, variant.stages)) {
                    return false;
                }
            }
        }

        const auto variants = get_table<format::Variant>(header.variants);
        return std::all_of(variants.begin(), variants.end(), [&](const format::Variant& variant) {
            return variant.pass < header.passes.count && contains(header.stages, variant.stages);
        });
    }

    bool ShaderLibrary::has_valid_stages() const noexcept {
        const format::Header& header = get_header();
        const auto            stages = get_table<format::Stage>(header.stages);
        return std::all_of(stages.begin(), stages.end(), [&](const format::Stage& stage) {
            if (!is_known_stage(stage.stage) || !contains(header.text, stage.entry_point)
                || !contains(header.code, stage.code) || stage.code.first % sizeof(u32) != 0
                || stage.code.count % sizeof(u32) != 0 || stage.code.count < SPIRV_HEADER_SIZE) {
                return false;
            }

            const byte* const code = get_records<byte>(header.code, stage.code).data();
            return *reinterpret_cast<const u32*>(code) == SPIRV_MAGIC;
        });
    }

    bool ShaderLibrary::has_valid_states() const noexcept {
        const format::Header& header = get_header();
        const auto            states = get_table<format::State>(header.states);
        const bool are_states_valid  = std::all_of(states.begin(), states.end(), [&](const format::State& state) {
            return contains(header.text, state.name) && contains(header.targets, state.targets)
                   && state.targets.count >= 1 && state.targets.count <= rhi::MAX_COLOR_TARGETS && is_valid(state);
        });

        const auto targets = get_table<format::ColorTarget>(header.targets);
        return are_states_valid && std::all_of(targets.begin(), targets.end(), [](const format::ColorTarget& target) {
                   return is_valid(target.blend) && target.write_mask <= static_cast<u8>(rhi::ColorMask::All);
               });
    }

} // namespace wmoge::shader
