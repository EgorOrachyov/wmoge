// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/core/export.hpp>
#include <wmoge/core/result.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/core/string_view.hpp>
#include <wmoge/core/types.hpp>
#include <wmoge/rhi/pipeline.hpp>
#include <wmoge/rhi/shader.hpp>
#include <wmoge/shader/library_format.hpp>
#include <wmoge/shader/pass.hpp>

namespace wmoge::shader {

    /** @brief Parts of a graphics pipeline that a library does not contain. */
    struct GraphicsPipelineInfo {
        const format::Variant*  variant = nullptr;
        StringView              state; ///< Name of one of the states. Empty if the pass has a single unnamed one.
        rhi::ShaderHandle       vertex_shader;
        rhi::ShaderHandle       mesh_shader;
        rhi::ShaderHandle       pixel_shader;
        Span<const rhi::Format> color_formats;
        rhi::Format             depth_format = rhi::Format::Undefined;
    };

    /**
     * @brief Reads compiled shaders in place from bytes that the caller has loaded.
     *
     * @par Lifetime
     * Everything returned borrows these bytes, which must outlive the library and stay unchanged.
     *
     * @par Thread safety
     * An open library never changes and can be used from any thread.
     */
    class ShaderLibrary {
    public:
        /**
         * @brief Validate the whole file. Return CorruptData for damaged contents, VersionMismatch for an unknown
         * version and InvalidArgument if the bytes are not aligned to format::ALIGNMENT.
         */
        [[nodiscard]] WG_ENGINE_API static Result<ShaderLibrary> open(Span<const byte> bytes) noexcept;

        /** @brief Return NotFound for a missing pass and VersionMismatch if the C++ code has another interface. */
        [[nodiscard]] WG_ENGINE_API Result<const format::Pass*> find_pass(const PassId& id) const noexcept;

        /** @brief Take the option index from the generated header. Return null if the variant was excluded. */
        [[nodiscard]] WG_ENGINE_API const format::Variant*
        find_variant(const format::Pass& pass, u32 option_index = 0) const noexcept;

        [[nodiscard]] WG_ENGINE_API bool
        has_stage(const format::Variant& variant, rhi::ShaderStage stage) const noexcept;

        /** @brief Describe a stage that the variant has, enforced in every build. */
        [[nodiscard]] WG_ENGINE_API rhi::ShaderDesc
        get_shader_desc(const format::Variant& variant, rhi::ShaderStage stage) const noexcept;

        /**
         * @brief Combine state, shaders and formats. The descriptor borrows the target storage, which needs one
         * element per color format. Return NotFound for an unknown state and InvalidArgument if the number of
         * formats does not fit the state or the storage.
         */
        [[nodiscard]] WG_ENGINE_API Result<rhi::GraphicsPipelineDesc>
        make_pipeline_desc(const GraphicsPipelineInfo& info, Span<rhi::ColorTargetDesc> target_storage) const noexcept;

        [[nodiscard]] WG_ENGINE_API StringView get_name(const format::Pass& pass) const noexcept;

    private:
        explicit ShaderLibrary(Span<const byte> bytes) noexcept
            : m_bytes(bytes) {}

        [[nodiscard]] const format::Header& get_header() const noexcept;
        [[nodiscard]] StringView get_text(format::Range range) const noexcept;

        template<typename T>
        [[nodiscard]] Span<const T> get_table(format::Section section) const noexcept;

        template<typename T>
        [[nodiscard]] Span<const T> get_records(format::Section section, format::Range range) const noexcept;

        [[nodiscard]] const format::Stage*
        find_stage(const format::Variant& variant, rhi::ShaderStage stage) const noexcept;

        [[nodiscard]] bool has_valid_sections() const noexcept;
        [[nodiscard]] bool has_valid_shaders() const noexcept;
        [[nodiscard]] bool has_valid_passes() const noexcept;
        [[nodiscard]] bool has_valid_stages() const noexcept;
        [[nodiscard]] bool has_valid_states() const noexcept;

    private:
        Span<const byte> m_bytes;
    };

} // namespace wmoge::shader
