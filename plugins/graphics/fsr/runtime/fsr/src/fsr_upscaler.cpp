// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "fsr_upscaler_internal.hpp"

#include <wmoge/core/log.hpp>
#include <wmoge/core/try.hpp>
#include <wmoge/debug_ui/tweakable.hpp>
#include <wmoge/fsr/shaders/fsr_changes_cs.generated.hpp>
#include <wmoge/fsr/shaders/fsr_clear_cs.generated.hpp>
#include <wmoge/fsr/shaders/fsr_combine_cs.generated.hpp>
#include <wmoge/fsr/shaders/fsr_flicker_cs.generated.hpp>
#include <wmoge/fsr/shaders/fsr_prepare_cs.generated.hpp>
#include <wmoge/fsr/shaders/fsr_reactivity_cs.generated.hpp>
#include <wmoge/fsr/shaders/fsr_shading_cs.generated.hpp>
#include <wmoge/fsr/shaders/fsr_sharpen_cs.generated.hpp>
#include <wmoge/shader/shader_library.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>

namespace wmoge::fsr {

    namespace {

        using shaders::fsr::FsrParams;

        constinit LogCategory LOG_FSR{.name = "fsr"};

        WG_TWEAKABLE(f32, FSR_SHARPNESS, 0.5f, 0.0f, 1.0f); ///< Zero skips the last pass.

        constexpr u32         GROUP_SIZE         = 8;
        constexpr u32         SHARPEN_GROUP_SIZE = 16;
        constexpr u32         CHANGES_MIP_COUNT  = 3;
        constexpr rhi::Format IMAGE_FORMAT       = rhi::Format::Rgba16Float;

        Status create_pipeline(
            rhi::Device&                 device,
            const shader::ShaderLibrary& library,
            const shader::PassId&        pass,
            rhi::ComputePipelineHandle&  out_pipeline
        ) noexcept {
            const auto found = library.find_pass(pass);
            WG_TRY(found.status());
            const shader::format::Variant* const variant = library.find_variant(*found.value());
            if (variant == nullptr) {
                return StatusCode::NotFound;
            }

            const auto shader = device.create_shader(library.get_shader_desc(*variant, rhi::ShaderStage::Compute));
            WG_TRY(shader.status());
            const auto pipeline = device.create_pipeline({.name = pass.shader, .shader = shader.value()});
            device.destroy(shader.value());
            WG_TRY(pipeline.status());
            out_pipeline = pipeline.value();
            return StatusCode::Ok;
        }

        [[nodiscard]] rhi::Extent3D get_half(const rhi::Extent3D& extent) noexcept {
            return {.width = std::max(extent.width / 2, 1u), .height = std::max(extent.height / 2, 1u)};
        }

        /** @brief Run a shader for each pixel. Does nothing without a pipeline, which only the null device allows. */
        template<typename Set>
        void run_shader(
            rdg::PassContext&          context,
            rhi::ComputePipelineHandle pipeline,
            const rhi::Extent3D&       extent,
            u32                        group_size,
            const Set&                 resources,
            const FsrParams&           params
        ) noexcept {
            if (pipeline) {
                rhi::CommandBuffer& commands = context.get_command_buffer();
                commands.bind_pipeline(pipeline);
                commands.bind_resources(1, resources.get_bindings());
                commands.set_root_constants(params);
                commands.dispatch(
                    (extent.width + group_size - 1) / group_size,
                    (extent.height + group_size - 1) / group_size
                );
            }
        }

        /** @brief Adds passes that all have the same constants. */
        struct PassList {
            struct Pass {
                rdg::GraphName                         name;
                rhi::ComputePipelineHandle             pipeline;
                rhi::Extent3D                          extent; ///< Threads.
                u32                                    group_size = GROUP_SIZE;
                std::initializer_list<rdg::TextureRef> reads;
                std::initializer_list<rdg::TextureRef> writes;
                rdg::BufferRef                         buffer; ///< Read if not null.
            };

            rdg::RenderGraph& graph;
            FsrParams         params;

            /** @brief Add a pass. `get_resources(PassContext&)` returns its binding set. */
            template<typename GetResources>
            void add(const Pass& desc, const GetResources& get_resources) const {
                graph.add_pass(
                    desc.name,
                    [&](rdg::PassBuilder& pass) {
                        for (const rdg::TextureRef texture : desc.reads) {
                            pass.read(texture, rhi::ShaderStage::Compute);
                        }

                        for (const rdg::TextureRef texture : desc.writes) {
                            pass.write(texture, rhi::ShaderStage::Compute);
                        }

                        if (desc.buffer) {
                            pass.read(desc.buffer, rhi::ShaderStage::Compute);
                        }
                    },
                    [get_resources,
                     values   = params,
                     pipeline = desc.pipeline,
                     extent   = desc.extent,
                     size     = desc.group_size](rdg::PassContext& context) {
                        run_shader(context, pipeline, extent, size, get_resources(context), values);
                    }
                );
            }
        };

        [[nodiscard]] Result<render::Upscaler*>
        create_upscaler(rhi::Device& device, Allocator& allocator, Span<const byte> shaders) {
            void* const storage =
                allocator.try_allocate(sizeof(FsrUpscaler), alignof(FsrUpscaler), WG_ALLOC_META("fsr"));
            if (storage == nullptr) {
                return StatusCode::OutOfMemory;
            }

            auto* const upscaler = std::construct_at(static_cast<FsrUpscaler*>(storage), device);
            if (const Status status = upscaler->initialize(shaders); !status) {
                std::destroy_at(upscaler);
                allocator.deallocate(upscaler);
                return status;
            }

            return static_cast<render::Upscaler*>(upscaler);
        }

    } // namespace

    Status TexturePair::create(
        rhi::Device&         device,
        StringView           name,
        rhi::Format          format,
        const rhi::Extent3D& extent
    ) noexcept {
        for (rhi::TextureHandle& texture : m_textures) {
            const auto created = device.create_texture({
                .name   = name,
                .format = format,
                .extent = extent,
                .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::Writable,
            });
            WG_TRY(created.status());
            texture = created.value();
        }

        return StatusCode::Ok;
    }

    void TexturePair::destroy(rhi::Device& device) noexcept {
        for (rhi::TextureHandle& texture : m_textures) {
            if (texture) {
                device.destroy(texture);
                texture = {};
            }
        }
    }

    void TexturePair::import(rdg::RenderGraph& graph, StringView name, u32 index, bool has_history) noexcept {
        // Later effects may read the result in any shader.
        constexpr Flags<rhi::ShaderStage> STAGES = rhi::ShaderStage::Pixel | rhi::ShaderStage::Compute;
        rdg::ImportDesc                   desc{
            .before        = rhi::ResourceState::ShaderRead,
            .after         = rhi::ResourceState::ShaderRead,
            .before_stages = STAGES,
            .after_stages  = STAGES,
        };
        old_ref      = has_history ? graph.import_texture(name, m_textures[1 - index], desc) : rdg::TextureRef();
        desc.discard = true;
        new_ref      = graph.import_texture(name, m_textures[index], desc);
    }

    FsrUpscaler::~FsrUpscaler() {
        destroy_textures();
        for (const rhi::ComputePipelineHandle pipeline :
             {m_pipelines.clear,
              m_pipelines.prepare,
              m_pipelines.changes,
              m_pipelines.shading,
              m_pipelines.reactivity,
              m_pipelines.flicker,
              m_pipelines.combine,
              m_pipelines.sharpen}) {
            if (pipeline) {
                m_device.destroy(pipeline);
            }
        }

        if (m_linear_clamp) {
            m_device.destroy(m_linear_clamp);
        }
    }

    Status FsrUpscaler::initialize(Span<const byte> shaders) noexcept {
        const auto sampler = m_device.create_sampler({
            .name      = "fsr",
            .address_u = rhi::AddressMode::ClampToEdge,
            .address_v = rhi::AddressMode::ClampToEdge,
            .address_w = rhi::AddressMode::ClampToEdge,
        });
        WG_TRY(sampler.status());
        m_linear_clamp = sampler.value();
        if (shaders.empty() && m_device.get_caps().adapter_type == rhi::AdapterType::Null) {
            return StatusCode::Ok;
        }

        const auto library = shader::ShaderLibrary::open(shaders);
        if (!library) {
            WG_LOG_ERROR(LOG_FSR, "Cannot open the shaders: {}", to_string(library.status().get_code()));
            return library.status();
        }

        const auto create = [&](const shader::PassId& pass, rhi::ComputePipelineHandle& out_pipeline) {
            return create_pipeline(m_device, library.value(), pass, out_pipeline);
        };
        WG_TRY(create(shaders::fsr_clear_cs::CLEAR_PASS, m_pipelines.clear));
        WG_TRY(create(shaders::fsr_prepare_cs::PREPARE_PASS, m_pipelines.prepare));
        WG_TRY(create(shaders::fsr_changes_cs::COMPARE_PASS, m_pipelines.changes));
        WG_TRY(create(shaders::fsr_shading_cs::FIND_PASS, m_pipelines.shading));
        WG_TRY(create(shaders::fsr_reactivity_cs::DECIDE_PASS, m_pipelines.reactivity));
        WG_TRY(create(shaders::fsr_flicker_cs::FIND_PASS, m_pipelines.flicker));
        WG_TRY(create(shaders::fsr_combine_cs::COMBINE_PASS, m_pipelines.combine));
        return create(shaders::fsr_sharpen_cs::SHARPEN_PASS, m_pipelines.sharpen);
    }

    void FsrUpscaler::destroy_textures() noexcept {
        for (TexturePair* const pair : {&m_accumulation, &m_brightness, &m_flicker_history, &m_image}) {
            pair->destroy(m_device);
        }

        m_extent        = {};
        m_output_extent = {};
        m_has_history   = false;
    }

    Status FsrUpscaler::create_textures(const rhi::Extent3D& extent, const rhi::Extent3D& output_extent) noexcept {
        destroy_textures();
        WG_TRY(m_accumulation.create(m_device, "fsr accumulation", rhi::Format::R8Unorm, extent));
        WG_TRY(m_brightness.create(m_device, "fsr brightness", rhi::Format::R16Float, extent));
        WG_TRY(m_flicker_history.create(m_device, "fsr flicker history", rhi::Format::Rgba16Float, extent));
        WG_TRY(m_image.create(m_device, "fsr image", IMAGE_FORMAT, output_extent));
        m_extent        = extent;
        m_output_extent = output_extent;
        return StatusCode::Ok;
    }

    void FsrUpscaler::add_changes_pass(
        rdg::RenderGraph&    graph,
        const rhi::Extent3D& extent,
        const FsrParams&     params,
        const ChangesImages& images
    ) const noexcept {
        constexpr auto GET_MIP = [](u32 mip) { return rhi::TextureRange{.base_mip = mip, .mip_count = 1}; };
        graph.add_pass(
            "fsr changes",
            [&](rdg::PassBuilder& pass) {
                for (const rdg::TextureRef texture : {images.brightness, images.near_motion, images.far_distance}) {
                    pass.read(texture, rhi::ShaderStage::Compute);
                }

                if (images.old_brightness != images.brightness) {
                    pass.read(images.old_brightness, rhi::ShaderStage::Compute);
                }

                pass.read(images.exposure_change, rhi::ShaderStage::Compute);
                pass.write(images.half_far_distance, rhi::ShaderStage::Compute);
                for (u32 mip = 0; mip < CHANGES_MIP_COUNT; ++mip) {
                    pass.write(images.changes, rhi::ShaderStage::Compute, GET_MIP(mip));
                }
            },
            [=, pipeline = m_pipelines.changes](rdg::PassContext& context) {
                const shaders::fsr_changes_cs::Set1 resources{
                    .brightness        = context.get_view(images.brightness),
                    .old_brightness    = context.get_view(images.old_brightness),
                    .near_motion       = context.get_view(images.near_motion),
                    .far_distance      = context.get_view(images.far_distance),
                    .exposure_change   = {.buffer = context.get_buffer(images.exposure_change)},
                    .half_far_distance = context.get_view(images.half_far_distance),
                    .mip0              = context.get_view(images.changes, GET_MIP(0)),
                    .mip1              = context.get_view(images.changes, GET_MIP(1)),
                    .mip2              = context.get_view(images.changes, GET_MIP(2)),
                };
                run_shader(context, pipeline, extent, GROUP_SIZE, resources, params);
            }
        );
    }

    Result<rdg::TextureRef> FsrUpscaler::add(const render::UpscalerInputs& inputs) noexcept {
        const rhi::Extent3D& extent = inputs.extent;
        const rhi::Extent3D& output = inputs.output_extent;
        if (extent != m_extent || output != m_output_extent) {
            WG_TRY(create_textures(extent, output));
        }

        const bool has_history = !inputs.is_cut && m_has_history;
        m_accumulation.import(inputs.graph, "fsr accumulation", m_index, has_history);
        m_brightness.import(inputs.graph, "fsr brightness", m_index, has_history);
        m_flicker_history.import(inputs.graph, "fsr flicker history", m_index, has_history);
        m_image.import(inputs.graph, "fsr image", m_index, has_history);

        f32            sharpness = FSR_SHARPNESS; // Without const, because MSVC warns about a constant in Shipping.
        const PassList passes{
            .graph  = inputs.graph,
            .params = {
                .size            = {extent.width, extent.height},
                .output_size     = {output.width, output.height},
                .jitter          = inputs.jitter,
                .previous_jitter = has_history ? m_jitter : inputs.jitter,
                .near_distance   = inputs.near_distance,
                .has_history     = has_history ? 1u : 0u,
                .jitter_count    = static_cast<f32>(inputs.jitter_count),
                .sharpness       = std::exp2(2.0f * sharpness - 2.0f),
            },
        };
        const auto create = [&](rdg::GraphName name, rhi::Format format, const rhi::Extent3D& size, u32 mips = 1) {
            return inputs.graph.create_texture(name, {.format = format, .extent = size, .mip_count = mips});
        };
        const rhi::Extent3D half           = get_half(extent);
        const auto          previous_depth = create("fsr previous depth", rhi::Format::R32Uint, extent);
        const auto          locks          = create("fsr locks", rhi::Format::R8Unorm, output);
        const auto          near_depth     = create("fsr near depth", rhi::Format::R32Float, extent);
        const auto          near_motion    = create("fsr near motion", rhi::Format::Rg16Float, extent);
        const auto          far_distance   = create("fsr far distance", rhi::Format::R16Float, extent);
        const auto          half_distance  = create("fsr half far distance", rhi::Format::R16Float, half);
        const auto          shading_change = create("fsr shading change", rhi::Format::R8Unorm, half);
        const auto          masks          = create("fsr masks", rhi::Format::Rgba8Unorm, extent);
        const auto          flicker        = create("fsr flicker", rhi::Format::R16Float, extent);

        // All three mips have to exist in small images too.
        const rhi::Extent3D changes_extent{.width = std::max(half.width, 4u), .height = std::max(half.height, 4u)};
        const auto          changes = create("fsr changes", rhi::Format::Rg16Float, changes_extent, CHANGES_MIP_COUNT);

        // Places without a history read something harmless, which the shaders ignore.
        const auto light            = inputs.light;
        const auto brightness       = m_brightness.new_ref;
        const auto old_brightness   = has_history ? m_brightness.old_ref : brightness;
        const auto accumulation     = m_accumulation.new_ref;
        const auto old_accumulation = has_history ? m_accumulation.old_ref : inputs.reactive;
        const auto flicker_history  = m_flicker_history.new_ref;
        const auto old_flicker      = has_history ? m_flicker_history.old_ref : light;
        const auto image            = m_image.new_ref;
        const auto old_image        = has_history ? m_image.old_ref : light;
        const auto depth            = inputs.depth;
        const auto motion           = inputs.motion;
        const auto reactive         = inputs.reactive;
        const auto exposure         = inputs.exposure_change;
        const auto sampler          = m_linear_clamp;

        // The locks have the size of the result, which is never smaller than the scene.
        passes.add(
            {.name = "fsr clear", .pipeline = m_pipelines.clear, .extent = output, .writes = {previous_depth, locks}},
            [=](rdg::PassContext& context) {
                return shaders::fsr_clear_cs::Set1{
                    .previous_depth = context.get_view(previous_depth),
                    .locks          = context.get_view(locks),
                };
            }
        );
        passes.add(
            {
                .name     = "fsr prepare",
                .pipeline = m_pipelines.prepare,
                .extent   = extent,
                .reads    = {light, depth, motion},
                .writes   = {near_depth, near_motion, previous_depth, far_distance, brightness},
            },
            [=](rdg::PassContext& context) {
                return shaders::fsr_prepare_cs::Set1{
                    .light          = context.get_view(light),
                    .depth          = context.get_view(depth),
                    .motion         = context.get_view(motion),
                    .near_depth     = context.get_view(near_depth),
                    .near_motion    = context.get_view(near_motion),
                    .previous_depth = context.get_view(previous_depth),
                    .far_distance   = context.get_view(far_distance),
                    .brightness     = context.get_view(brightness),
                };
            }
        );
        add_changes_pass(
            inputs.graph,
            extent,
            passes.params,
            {
                .brightness        = brightness,
                .old_brightness    = old_brightness,
                .near_motion       = near_motion,
                .far_distance      = far_distance,
                .exposure_change   = exposure,
                .half_far_distance = half_distance,
                .changes           = changes,
            }
        );
        passes.add(
            {
                .name     = "fsr shading change",
                .pipeline = m_pipelines.shading,
                .extent   = half,
                .reads    = {changes},
                .writes   = {shading_change},
            },
            [=](rdg::PassContext& context) {
                return shaders::fsr_shading_cs::Set1{
                    .changes        = context.get_view(changes),
                    .linear_clamp   = sampler,
                    .shading_change = context.get_view(shading_change),
                };
            }
        );
        passes.add(
            {
                .name     = "fsr reactivity",
                .pipeline = m_pipelines.reactivity,
                .extent   = extent,
                .reads =
                    {previous_depth, near_motion, near_depth, reactive, old_accumulation, shading_change, brightness},
                .writes = {masks, locks, accumulation},
            },
            [=](rdg::PassContext& context) {
                return shaders::fsr_reactivity_cs::Set1{
                    .previous_depth   = context.get_view(previous_depth),
                    .near_motion      = context.get_view(near_motion),
                    .near_depth       = context.get_view(near_depth),
                    .reactive         = context.get_view(reactive),
                    .old_accumulation = context.get_view(old_accumulation),
                    .shading_change   = context.get_view(shading_change),
                    .brightness       = context.get_view(brightness),
                    .linear_clamp     = sampler,
                    .masks            = context.get_view(masks),
                    .locks            = context.get_view(locks),
                    .accumulation     = context.get_view(accumulation),
                };
            }
        );
        passes.add(
            {
                .name     = "fsr flicker",
                .pipeline = m_pipelines.flicker,
                .extent   = extent,
                .reads    = {masks, near_motion, old_flicker, half_distance, brightness},
                .writes   = {flicker_history, flicker},
                .buffer   = exposure,
            },
            [=](rdg::PassContext& context) {
                return shaders::fsr_flicker_cs::Set1{
                    .masks               = context.get_view(masks),
                    .near_motion         = context.get_view(near_motion),
                    .old_flicker_history = context.get_view(old_flicker),
                    .half_far_distance   = context.get_view(half_distance),
                    .brightness          = context.get_view(brightness),
                    .exposure_change     = {.buffer = context.get_buffer(exposure)},
                    .linear_clamp        = sampler,
                    .flicker_history     = context.get_view(flicker_history),
                    .flicker             = context.get_view(flicker),
                };
            }
        );
        passes.add(
            {
                .name     = "fsr combine",
                .pipeline = m_pipelines.combine,
                .extent   = output,
                .reads    = {masks, near_motion, old_image, half_distance, flicker, light, locks},
                .writes   = {image},
                .buffer   = exposure,
            },
            [=](rdg::PassContext& context) {
                return shaders::fsr_combine_cs::Set1{
                    .masks             = context.get_view(masks),
                    .near_motion       = context.get_view(near_motion),
                    .old_image         = context.get_view(old_image),
                    .half_far_distance = context.get_view(half_distance),
                    .flicker           = context.get_view(flicker),
                    .light             = context.get_view(light),
                    .locks             = context.get_view(locks),
                    .exposure_change   = {.buffer = context.get_buffer(exposure)},
                    .linear_clamp      = sampler,
                    .image             = context.get_view(image),
                };
            }
        );

        m_jitter      = inputs.jitter;
        m_index       = 1 - m_index;
        m_has_history = true;
        if (sharpness <= 0.0f) {
            return image;
        }

        const auto sharp = create("fsr sharp image", IMAGE_FORMAT, output);
        passes.add(
            {
                .name       = "fsr sharpen",
                .pipeline   = m_pipelines.sharpen,
                .extent     = output,
                .group_size = SHARPEN_GROUP_SIZE,
                .reads      = {image},
                .writes     = {sharp},
            },
            [=](rdg::PassContext& context) {
                return shaders::fsr_sharpen_cs::Set1{
                    .image  = context.get_view(image),
                    .output = context.get_view(sharp),
                };
            }
        );
        return sharp;
    }

    render::UpscalerType get_upscaler_type(Span<const byte> shaders) noexcept {
        return {.create = &create_upscaler, .shaders = shaders};
    }

} // namespace wmoge::fsr
