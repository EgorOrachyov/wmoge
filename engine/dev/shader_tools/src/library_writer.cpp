// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "library_writer_internal.hpp"

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/shader/library_format.hpp>

#include <cstddef>
#include <cstring>
#include <limits>

namespace wmoge::shader_tools {

    namespace {

        namespace format = shader::format;

        static_assert(std::has_unique_object_representations_v<format::Shader>);
        static_assert(std::has_unique_object_representations_v<format::Pass>);
        static_assert(std::has_unique_object_representations_v<format::Variant>);
        static_assert(std::has_unique_object_representations_v<format::Stage>);

        /** @brief Collects records. Every record without unique bytes is written over zeroed memory. */
        class LibraryWriter {
        public:
            void add_shader(const ShaderDecl& shader, const CompiledStages& compiled) {
                format::Shader record{
                    .interface_hash     = shader.interface_hash,
                    .name               = add_text(shader.name),
                    .passes             = {count(m_passes), static_cast<u32>(shader.passes.size())},
                    .bindings           = {count(m_bindings), static_cast<u32>(shader.bindings.size())},
                    .root_constant_size = shader.root_constant_size,
                    .reserved           = 0,
                };
                for (const BindingDecl& binding : shader.bindings) {
                    add_binding(binding.binding);
                }

                const u32 shader_index = count(m_shaders);
                m_shaders.push_back(record);
                for (usize i = 0; i < shader.passes.size(); ++i) {
                    add_pass(shader, i, shader_index, compiled);
                }
            }

            [[nodiscard]] std::string finish(std::string& out_bytes) {
                format::Header header;
                std::string    body;
                header.shaders  = append(body, m_shaders);
                header.passes   = append(body, m_passes);
                header.variants = append(body, m_variants);
                header.stages   = append(body, m_stages);
                header.states   = append(body, m_states);
                header.targets  = append(body, m_targets);
                header.bindings = append(body, m_bindings);
                header.text     = append(body, m_text);
                header.code     = append(body, m_code);
                if (body.size() > std::numeric_limits<u32>::max() - sizeof(header)) {
                    return "the shader library is larger than 4 GiB";
                }

                header.file_size = static_cast<u32>(sizeof(header) + body.size());
                out_bytes.assign(reinterpret_cast<const char*>(&header), sizeof(header));
                out_bytes += body;

                constexpr usize START    = offsetof(format::Header, checksum) + sizeof(u64);
                const u64       checksum = compute_checksum(std::as_bytes(Span<const char>(out_bytes)).subspan(START));
                std::memcpy(out_bytes.data() + offsetof(format::Header, checksum), &checksum, sizeof(checksum));
                return {};
            }

        private:
            template<typename T>
            [[nodiscard]] static u32 count(const std::vector<T>& records) {
                return static_cast<u32>(records.size());
            }

            template<typename T>
            [[nodiscard]] static format::Section append(std::string& body, const std::vector<T>& records) {
                body.resize((body.size() + format::ALIGNMENT - 1) / format::ALIGNMENT * format::ALIGNMENT);
                const format::Section section{static_cast<u32>(sizeof(format::Header) + body.size()), count(records)};
                body.append(reinterpret_cast<const char*>(records.data()), records.size() * sizeof(T));
                return section;
            }

            [[nodiscard]] format::Range add_text(const std::string& text) {
                const auto [known, is_new] = m_known_text.try_emplace(text);
                if (is_new) {
                    known->second = {count(m_text), static_cast<u32>(text.size())};
                    m_text.insert(m_text.end(), text.begin(), text.end());
                }

                return known->second;
            }

            [[nodiscard]] format::Range add_code(const std::string& code) {
                const auto [known, is_new] = m_known_code.try_emplace(code);
                if (is_new) {
                    known->second = {count(m_code), static_cast<u32>(code.size())};
                    m_code.insert(m_code.end(), code.begin(), code.end());
                }

                return known->second;
            }

            /** @brief Keep the padding of the record zero, so that the file is deterministic. */
            void add_binding(const rhi::ShaderBinding& binding) {
                rhi::ShaderBinding record;
                std::memset(static_cast<void*>(&record), 0, sizeof(record));
                record.set      = binding.set;
                record.slot     = binding.slot;
                record.type     = binding.type;
                RawBinding& raw = m_bindings.emplace_back();
                std::memcpy(raw.bytes, &record, sizeof(record));
            }

            void add_pass(const ShaderDecl& shader, usize index, u32 shader_index, const CompiledStages& compiled) {
                const PassDecl& pass       = shader.passes[index];
                const u32       pass_index = count(m_passes);
                m_passes.push_back({
                    .name     = add_text(pass.name),
                    .variants = {count(m_variants), static_cast<u32>(pass.variants.size())},
                    .states   = {count(m_states), static_cast<u32>(pass.states.size())},
                    .shader   = shader_index,
                });
                for (u32 variant = 0; variant < pass.variants.size(); ++variant) {
                    const u32 stage_count = pass.variants[variant] ? static_cast<u32>(pass.stages.size()) : 0;
                    m_variants.push_back({.pass = pass_index, .stages = {count(m_stages), stage_count}});
                    for (usize stage = 0; stage < stage_count; ++stage) {
                        const CompiledStage& result = compiled.at({shader.name, index, variant, stage});
                        format::Stage&       record = m_stages.emplace_back();
                        record.stage                = pass.stages[stage].stage;
                        record.entry_point          = add_text(pass.stages[stage].entry_point);
                        record.code                 = add_code(result.code);
                        std::copy(result.group_size.begin(), result.group_size.end(), record.group_size);
                    }
                }

                for (const StateDecl& state : pass.states) {
                    add_state(state);
                }
            }

            void add_state(const StateDecl& state) {
                m_states.push_back({
                    .name          = add_text(state.name),
                    .targets       = {count(m_targets), static_cast<u32>(state.targets.size())},
                    .depth_bias    = state.depth_bias,
                    .topology      = state.topology,
                    .fill_mode     = state.fill_mode,
                    .cull_mode     = state.cull_mode,
                    .depth_stencil = state.depth_stencil,
                    .reserved      = {},
                });
                for (const rhi::ColorTargetDesc& target : state.targets) {
                    m_targets.push_back({.blend = target.blend, .write_mask = target.write_mask.bits()});
                }
            }

        private:
            struct alignas(rhi::ShaderBinding) RawBinding {
                byte bytes[sizeof(rhi::ShaderBinding)] = {};
            };

            std::vector<format::Shader>          m_shaders;
            std::vector<format::Pass>            m_passes;
            std::vector<format::Variant>         m_variants;
            std::vector<format::Stage>           m_stages;
            std::vector<format::State>           m_states;
            std::vector<format::ColorTarget>     m_targets;
            std::vector<RawBinding>              m_bindings;
            std::vector<char>                    m_text;
            std::vector<char>                    m_code;
            std::map<std::string, format::Range> m_known_text;
            std::map<std::string, format::Range> m_known_code;
        };

    } // namespace

    std::string write_library(const ShaderSet& shaders, const CompiledStages& stages, std::string& out_bytes) {
        LibraryWriter writer;
        for (const auto& [name, shader] : shaders) {
            if (!shader.passes.empty()) {
                writer.add_shader(shader, stages);
            }
        }

        return writer.finish(out_bytes);
    }

} // namespace wmoge::shader_tools
