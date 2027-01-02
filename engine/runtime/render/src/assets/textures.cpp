// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "../log_internal.hpp"
#include "textures_internal.hpp"

#include <wmoge/core/profile.hpp>
#include <wmoge/core/try.hpp>

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

namespace wmoge::render {

    rhi::Format to_rhi_format(TextureFormat format) noexcept {
        switch (format) {
            case TextureFormat::Rgba8:
                return rhi::Format::Rgba8Unorm;
            case TextureFormat::Rgba8Srgb:
                return rhi::Format::Rgba8UnormSrgb;
            case TextureFormat::Rgba16Float:
                return rhi::Format::Rgba16Float;
            case TextureFormat::Bc4:
                return rhi::Format::Bc4Unorm;
            case TextureFormat::Bc5:
                return rhi::Format::Bc5Unorm;
            case TextureFormat::Bc6h:
                return rhi::Format::Bc6hUfloat;
            case TextureFormat::Bc7:
                return rhi::Format::Bc7Unorm;
            case TextureFormat::Bc7Srgb:
                return rhi::Format::Bc7UnormSrgb;
        }

        return rhi::Format::Undefined;
    }

    bool is_valid_texture(const TextureDesc& desc) noexcept {
        constexpr u32 MAX_SIZE   = 16384;
        constexpr u32 MAX_DEPTH  = 2048;
        constexpr u32 MAX_LAYERS = 2048;
        constexpr u32 MAX_MIPS   = 15;

        const u32 size = std::max({desc.width, desc.height, desc.depth});
        return desc.width > 0 && desc.height > 0 && desc.depth > 0 && desc.layers > 0 && desc.mips > 0
               && size <= MAX_SIZE && desc.depth <= MAX_DEPTH && desc.layers <= MAX_LAYERS && desc.mips <= MAX_MIPS
               && desc.mips <= static_cast<u32>(std::bit_width(size)) && desc.base_mip < desc.mips
               && to_rhi_format(desc.format) != rhi::Format::Undefined && (desc.depth == 1 || desc.layers == 1)
               && (!desc.cube || (desc.width == desc.height && desc.depth == 1 && desc.layers % 6 == 0));
    }

    u64 get_mip_size(const TextureDesc& desc, u32 mip) noexcept {
        const u64 size = rhi::get_region_size(
            to_rhi_format(desc.format),
            std::max(desc.width >> mip, 1u),
            std::max(desc.height >> mip, 1u),
            std::max(desc.depth >> mip, 1u)
        );
        return size * desc.layers;
    }

    u64 get_mips_size(const TextureDesc& desc, u32 first_mip, u32 end_mip) noexcept {
        u64 size = 0;
        for (u32 mip = first_mip; mip < end_mip; ++mip) {
            size = align_mip(size) + get_mip_size(desc, mip);
        }

        return size;
    }

} // namespace wmoge::render

namespace wmoge::render::detail {

    namespace {

        constexpr u32  MAX_CHANGES    = 256;
        constexpr u32  MAX_NEW        = 16; ///< Textures that grow at the same time, because they need memory twice.
        constexpr u32  WAITING_FRAMES = 4;  ///< More than any device keeps in flight.
        constexpr auto SHADER_STAGES  = rhi::ShaderStage::Pixel | rhi::ShaderStage::Compute;

        constexpr u32 EMPTY_CUBEMAP_LAYERS = 12; ///< Shaders expect an array.

    } // namespace

    Textures::Textures(Allocator& allocator, rhi::Device& device, rhi::Uploader& uploader) noexcept
        : m_allocator(allocator),
          m_device(device),
          m_uploader(uploader),
          m_textures(allocator),
          m_changes(allocator),
          m_retired(allocator) {}

    Status Textures::initialize(const RendererSettings& settings) noexcept {
        WG_TRY(m_textures.try_reserve(settings.max_textures, WG_ALLOC_META("render textures")));
        WG_TRY(m_changes.try_reserve(MAX_CHANGES, WG_ALLOC_META("render textures")));
        WG_TRY(m_retired.try_reserve(MAX_CHANGES, WG_ALLOC_META("render textures")));
        WG_TRY(m_completions.initialize({.allocator = m_allocator, .capacity = MAX_CHANGES}));
        m_is_available = true;

        rhi::TextureHandle* const replacements[] = {&m_white, &m_black, &m_flat};
        for (rhi::TextureHandle* const replacement : replacements) {
            const auto texture = m_device.create_texture({
                .name   = replacement == &m_white   ? "white"
                          : replacement == &m_black ? "black"
                                                    : "flat normal",
                .format = rhi::Format::Rgba8Unorm,
                .extent = {.width = 1, .height = 1},
                .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySource,
            });
            WG_TRY(texture.status());
            *replacement = texture.value();
        }

        const auto volume = m_device.create_texture({
            .name   = "empty volume",
            .type   = rhi::TextureType::Texture3D,
            .format = rhi::Format::Rgba8Unorm,
            .extent = {.width = 1, .height = 1},
            .usage  = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination,
        });
        WG_TRY(volume.status());
        m_volume            = volume.value();
        const auto cubemaps = m_device.create_texture({
            .name        = "empty cubemaps",
            .type        = rhi::TextureType::Cube,
            .format      = rhi::Format::Rgba8Unorm,
            .extent      = {.width = 1, .height = 1},
            .layer_count = EMPTY_CUBEMAP_LAYERS,
            .usage       = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination,
        });
        WG_TRY(cubemaps.status());
        m_cubemaps         = cubemaps.value();
        const auto cubemap = m_device.create_texture({
            .name        = "empty cubemap",
            .type        = rhi::TextureType::Cube,
            .format      = rhi::Format::Rgba8Unorm,
            .extent      = {.width = 1, .height = 1},
            .layer_count = 6,
            .usage       = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDestination,
        });
        WG_TRY(cubemap.status());
        m_cubemap = cubemap.value();

        constexpr rhi::AddressMode MODES[WRAP_COUNT] = {
            rhi::AddressMode::Repeat,
            rhi::AddressMode::ClampToEdge,
            rhi::AddressMode::MirroredRepeat,
        };
        for (usize i = 0; i < FILTER_COUNT * WRAP_COUNT; ++i) {
            const bool             is_linear = i < WRAP_COUNT;
            const rhi::Filter      filter    = is_linear ? rhi::Filter::Linear : rhi::Filter::Nearest;
            const rhi::AddressMode mode      = MODES[i % WRAP_COUNT];
            const auto             sampler   = m_device.create_sampler({
                .name           = "material",
                .min_filter     = filter,
                .mag_filter     = filter,
                .mip_filter     = rhi::Filter::Linear,
                .address_u      = mode,
                .address_v      = mode,
                .address_w      = mode,
                .max_anisotropy = is_linear ? std::clamp(m_device.get_caps().max_anisotropy, 1u, 8u) : 1u,
            });
            WG_TRY(sampler.status());
            m_samplers[i] = sampler.value();
        }

        return StatusCode::Ok;
    }

    void Textures::shutdown() noexcept {
        if (!m_is_available) {
            return;
        }

        m_is_available = false;
        m_textures.for_each([&](Handle<Texture>, TextureRecord& record) { cancel_block(record); });
        m_uploader.cancel_all(m_completions);
        m_completions.drain([](const rhi::Completion&) {});
        m_changes.for_each([&](Handle<TextureChange>, TextureChange& change) { m_device.destroy(change.texture); });
        m_textures.for_each([&](Handle<Texture>, TextureRecord& record) {
            if (record.texture) {
                m_device.destroy(record.texture);
            }
        });
        for (const RetiredTexture& retired : m_retired) {
            m_device.destroy(retired.texture);
        }

        for (const rhi::TextureHandle texture : {m_white, m_black, m_flat, m_volume, m_cubemaps, m_cubemap}) {
            if (texture) {
                m_device.destroy(texture);
            }
        }

        for (const rhi::SamplerHandle sampler : m_samplers) {
            if (sampler) {
                m_device.destroy(sampler);
            }
        }

        m_retired.clear();
        m_changes.release();
        m_textures.release();
    }

    Result<Handle<Texture>> Textures::create_texture(const TextureData& data) noexcept {
        if (!is_valid_texture(data.desc) || data.mips.size() > MAX_TEXTURE_PART_SIZE
            || data.mips.size() != get_mips_size(data.desc, 0, data.desc.mips)) {
            return StatusCode::InvalidArgument;
        }

        const Handle<Texture> handle = reserve_texture();
        if (!handle) {
            return StatusCode::OutOfCapacity;
        }

        // The data is not available later, so the upload has to start at once.
        TextureRecord& record = m_textures.get(handle);
        record.desc           = data.desc;
        prepare_mips(handle, data.mips);
        const bool   is_prepared = bool(record.block);
        const Status status =
            is_prepared ? load_mips(handle, 0, data.mips).status() : Status(StatusCode::OutOfCapacity);
        if (!status || !record.change) {
            destroy_texture(handle);
            return status ? Status(StatusCode::OutOfCapacity) : status;
        }

        return handle;
    }

    void Textures::destroy_texture(Handle<Texture> texture) noexcept {
        clear_texture(texture);
        free_texture(texture);
    }

    Handle<Texture> Textures::reserve_texture() noexcept {
        const Handle<Texture> handle = m_textures.try_emplace();
        if (!handle) {
            WG_LOG_ERROR(LOG_RENDER, "Too many textures. Raise render.max_textures");
        }

        return handle;
    }

    void Textures::clear_texture(Handle<Texture> texture) noexcept {
        TextureRecord& record = m_textures.get(texture);
        cancel_block(record);
        cancel_change(record);
        if (record.texture) {
            retire(record.texture);
        }

        const asset::AssetIndex asset = record.asset;
        record                        = {};
        record.asset                  = asset;
    }

    void Textures::prepare_mips(Handle<Texture> texture, Span<const byte> data) noexcept {
        TextureRecord& record = m_textures.get(texture);
        const auto     block  = m_uploader.reserve(data.size());
        if (block) {
            std::memcpy(block.value().data.data(), data.data(), data.size());
            record.block = block.value().handle;
        }
    }

    Result<bool> Textures::load_mips(Handle<Texture> handle, u32 first_mip, Span<const byte> data) noexcept {
        TextureRecord& record = m_textures.get(handle);
        if (!record.change) {
            if (record.texture && record.first_mip <= first_mip) {
                cancel_block(record);
                return true;
            }

            if (m_changes.size() >= MAX_NEW) {
                return false;
            }

            const auto texture = create_image(record.desc, first_mip, record.desc.mips);
            WG_TRY(texture.status());
            record.change = m_changes.emplace(
                TextureChange{
                    .owner     = handle,
                    .texture   = texture.value(),
                    .first_mip = first_mip,
                    .frame     = m_frame,
                    .stage     = TextureChange::Stage::Copy,
                }
            );
        }

        TextureChange& change = m_changes.get(record.change);
        if (change.stage == TextureChange::Stage::Failed) {
            cancel_change(record);
            return StatusCode::DeviceLost;
        }

        // Only the uploader may touch the texture from now on.
        const bool is_first = !record.texture && change.stage == TextureChange::Stage::Copy;
        const bool is_ready = change.stage == TextureChange::Stage::Copied && m_frame - change.frame >= WAITING_FRAMES;
        if (change.first_mip == first_mip && (is_first || is_ready)) {
            const Status status = upload(record, change, data);
            if (!status && status != StatusCode::OutOfCapacity) {
                cancel_change(record);
                return status;
            }
        }

        return false;
    }

    /** @brief Start the upload of the new mips. OutOfCapacity means that there is no staging memory right now. */
    Status Textures::upload(TextureRecord& record, TextureChange& change, Span<const byte> data) noexcept {
        if (!record.block) {
            prepare_mips(change.owner, data);
            if (!record.block) {
                return StatusCode::OutOfCapacity;
            }
        }

        rhi::TextureUploadRegion regions[rhi::TextureUploadDesc::MAX_REGIONS];
        const u32                end_mip = record.texture ? record.first_mip : record.desc.mips;
        const u32                count   = end_mip - change.first_mip;
        u64                      offset  = 0;
        for (u32 i = 0; i < count; ++i) {
            offset     = align_mip(offset);
            regions[i] = {.offset = offset, .mip = i, .base_layer = 0, .layer_count = record.desc.layers};
            offset += get_mip_size(record.desc, change.first_mip + i);
        }

        WG_TRY(m_uploader.submit({
            .block        = record.block,
            .destination  = change.texture,
            .regions      = Span<const rhi::TextureUploadRegion>(regions).first(count),
            .final_state  = rhi::ResourceState::ShaderRead,
            .final_stages = SHADER_STAGES,
            .queue        = &m_completions,
            .user_data    = record.change.hash(),
        }));
        record.block = {};
        change.stage = TextureChange::Stage::Uploading;
        return StatusCode::Ok;
    }

    void Textures::trim_mips(Handle<Texture> handle, u32 first_mip) noexcept {
        TextureRecord& record = m_textures.get(handle);
        cancel_block(record);

        // A change that already leads to the wanted size continues.
        if (record.change) {
            const TextureChange& change = m_changes.get(record.change);
            if (change.first_mip == first_mip && first_mip > record.first_mip) {
                return;
            }

            cancel_change(record);
        }

        if (!record.texture || record.first_mip >= first_mip) {
            return;
        }

        const auto texture = create_image(record.desc, first_mip, record.desc.mips);
        if (!texture) {
            return; // The larger texture stays. Trimming later tries again.
        }

        record.change = m_changes.try_emplace(
            TextureChange{
                .owner     = handle,
                .texture   = texture.value(),
                .first_mip = first_mip,
                .frame     = m_frame,
                .stage     = TextureChange::Stage::Copy,
            }
        );
        if (!record.change) {
            m_device.destroy(texture.value());
        }
    }

    u64 Textures::get_memory_size(Handle<Texture> texture) const noexcept {
        const TextureRecord& record = m_textures.get(texture);
        if (!record.texture && !record.change) {
            return 0;
        }

        // Count the result of a change, because the old texture is gone soon.
        const u32 first_mip = record.change ? m_changes.get(record.change).first_mip : record.first_mip;
        return get_mips_size(record.desc, first_mip, record.desc.mips);
    }

    u32 Textures::get_shader_index(Handle<Texture> texture, TextureUse use) const noexcept {
        const TextureRecord* const record   = m_textures.find(texture);
        const rhi::TextureHandle   fallback = use == TextureUse::Normal ? m_flat : m_white;
        return m_device.get_shader_index(record != nullptr && record->texture ? record->texture : fallback).value;
    }

    u32 Textures::get_sampler_index(TextureFilter filter, TextureWrap wrap) const noexcept {
        return m_device.get_shader_index(m_samplers[static_cast<usize>(filter) * WRAP_COUNT + static_cast<usize>(wrap)])
            .value;
    }

    Result<rhi::TextureHandle> Textures::create_image(const TextureDesc& desc, u32 first_mip, u32 end_mip) noexcept {
        const rhi::TextureType type = desc.cube        ? rhi::TextureType::Cube
                                      : desc.depth > 1 ? rhi::TextureType::Texture3D
                                                       : rhi::TextureType::Texture2D;
        return m_device.create_texture({
            .name   = "texture asset",
            .type   = type,
            .format = to_rhi_format(desc.format),
            .extent =
                {
                    .width  = std::max(desc.width >> first_mip, 1u),
                    .height = std::max(desc.height >> first_mip, 1u),
                    .depth  = std::max(desc.depth >> first_mip, 1u),
                },
            .mip_count   = end_mip - first_mip,
            .layer_count = desc.layers,
            .usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopySource | rhi::TextureUsage::CopyDestination,
        });
    }

    void Textures::update(rdg::RenderGraph& graph, u32 frame) noexcept {
        WG_PROFILE_FUNCTION();
        m_frame = frame;
        import_replacements(graph);

        collect_uploads();
        m_changes.for_each([&](Handle<TextureChange> handle, TextureChange& change) {
            const TextureRecord* const record = change.owner ? m_textures.find(change.owner) : nullptr;
            if (record == nullptr || !record->texture) {
                if (record != nullptr && change.stage == TextureChange::Stage::Uploaded) {
                    finish_change(handle);
                }
                return;
            }

            const bool is_smaller = change.first_mip > record->first_mip;
            if (change.stage == TextureChange::Stage::Copy) {
                add_copy_pass(graph, change);
            } else if (change.stage == TextureChange::Stage::Uploaded
                       || (change.stage == TextureChange::Stage::Copied && is_smaller)) {
                finish_change(handle);
            }
        });

        usize count = 0;
        while (count < m_retired.size() && frame - m_retired[count].frame >= WAITING_FRAMES) {
            m_device.destroy(m_retired[count].texture);
            ++count;
        }

        std::move(m_retired.begin() + count, m_retired.end(), m_retired.begin());
        m_retired.resize(m_retired.size() - count);
    }

    void Textures::collect_uploads() noexcept {
        rhi::Completion completions[16];
        usize           count = 0;
        while ((count = m_completions.poll(completions)) > 0) {
            for (usize i = 0; i < count; ++i) {
                const auto     handle = asset::to_handle<TextureChange>({completions[i].user_data});
                TextureChange& change = m_changes.get(handle);
                if (change.owner) {
                    change.stage =
                        completions[i].status ? TextureChange::Stage::Uploaded : TextureChange::Stage::Failed;
                } else {
                    m_device.destroy(change.texture);
                    m_changes.destroy(handle);
                }
            }
        }
    }

    void Textures::import_replacements(rdg::RenderGraph& graph) noexcept {
        const rdg::ImportDesc desc{
            .before        = m_needs_clear ? rhi::ResourceState::Undefined : rhi::ResourceState::ShaderRead,
            .after         = rhi::ResourceState::ShaderRead,
            .before_stages = m_needs_clear ? Flags<rhi::ShaderStage>() : SHADER_STAGES,
            .after_stages  = SHADER_STAGES,
        };
        m_white_ref    = graph.import_texture("white", m_white, desc);
        m_black_ref    = graph.import_texture("black", m_black, desc);
        m_volume_ref   = graph.import_texture("empty volume", m_volume, desc);
        m_cubemaps_ref = graph.import_texture("empty cubemaps", m_cubemaps, desc);
        m_cubemap_ref  = graph.import_texture("empty cubemap", m_cubemap, desc);
        if (!m_needs_clear) {
            return;
        }

        // Give the replacements their contents without waiting for an upload.
        m_needs_clear              = false;
        const rdg::TextureRef flat = graph.import_texture("flat normal", m_flat, desc);
        graph.add_pass(
            "clear replacements",
            [&](rdg::PassBuilder& pass) {
                pass.render_target(0, m_white_ref, rhi::LoadOp::Clear, {1.0f, 1.0f, 1.0f, 1.0f});
                pass.render_target(1, flat, rhi::LoadOp::Clear, {0.5f, 0.5f, 1.0f, 1.0f});
                pass.render_target(2, m_black_ref, rhi::LoadOp::Clear);
            },
            [](rdg::PassContext&) {}
        );

        graph.add_pass(
            "fill replacements",
            [&](rdg::PassBuilder& pass) {
                pass.copy_source(m_black_ref);
                pass.copy_destination(m_volume_ref);
                pass.copy_destination(m_cubemaps_ref);
                pass.copy_destination(m_cubemap_ref);
            },
            [black = m_black, volume = m_volume, cubemaps = m_cubemaps, cubemap = m_cubemap](
                rdg::PassContext& context
            ) {
                rhi::CommandBuffer& commands = context.get_command_buffer();
                commands.copy_texture({.source = {.texture = black}, .destination = volume});
                for (u32 layer = 0; layer < EMPTY_CUBEMAP_LAYERS; ++layer) {
                    commands.copy_texture(
                        {.source = {.texture = black}, .destination = cubemaps, .destination_base_layer = layer}
                    );
                }

                for (u32 layer = 0; layer < 6; ++layer) {
                    commands.copy_texture(
                        {.source = {.texture = black}, .destination = cubemap, .destination_base_layer = layer}
                    );
                }
            }
        );

        // Materials of this frame already use them through the table, which the graph cannot see.
        graph.add_pass(
            "show replacements",
            [&](rdg::PassBuilder& pass) {
                pass.read(m_white_ref, SHADER_STAGES);
                pass.read(m_black_ref, SHADER_STAGES);
                pass.read(flat, SHADER_STAGES);
                pass.read(m_volume_ref, SHADER_STAGES);
                pass.read(m_cubemaps_ref, SHADER_STAGES);
                pass.read(m_cubemap_ref, SHADER_STAGES);
                pass.keep();
            },
            [](rdg::PassContext&) {}
        );
    }

    rdg::TextureRef Textures::import(rdg::RenderGraph& graph, Handle<Texture> texture) noexcept {
        TextureRecord& record = m_textures.get(texture);
        if (!record.ref || record.ref_frame != m_frame) {
            record.ref_frame = m_frame;
            record.ref       = graph.import_texture(
                "texture",
                record.texture,
                {
                    .before        = rhi::ResourceState::ShaderRead,
                    .after         = rhi::ResourceState::ShaderRead,
                    .before_stages = SHADER_STAGES,
                    .after_stages  = SHADER_STAGES,
                }
            );
        }

        return record.ref;
    }

    void Textures::add_copy_pass(rdg::RenderGraph& graph, TextureChange& change) noexcept {
        const TextureRecord&  record  = m_textures.get(change.owner);
        const u32             first   = std::max(change.first_mip, record.first_mip);
        const u32             layers  = record.desc.layers;
        const u32             count   = record.desc.mips - first;
        const u32             old_mip = first - record.first_mip;
        const u32             new_mip = first - change.first_mip;
        const rdg::TextureRef old     = import(graph, change.owner);
        const rdg::TextureRef target  = graph.import_texture(
            "new texture",
            change.texture,
            {
                .before       = rhi::ResourceState::Undefined,
                .after        = rhi::ResourceState::ShaderRead,
                .after_stages = SHADER_STAGES,
            }
        );
        graph.add_pass(
            "copy mips",
            [&](rdg::PassBuilder& pass) {
                pass.copy_source(old, {.base_mip = old_mip, .mip_count = count});
                pass.copy_destination(target, {.base_mip = new_mip, .mip_count = count});
            },
            [=, source = record.texture, destination = change.texture](rdg::PassContext& context) {
                for (u32 i = 0; i < count; ++i) {
                    context.get_command_buffer().copy_texture({
                        .source          = {.texture = source, .mip = old_mip + i, .layer_count = layers},
                        .destination     = destination,
                        .destination_mip = new_mip + i,
                    });
                }
            }
        );

        // Draws of this frame still use the old texture, so the graph has to bring it back first.
        graph.add_pass(
            "show old texture",
            [&](rdg::PassBuilder& pass) {
                pass.read(old, SHADER_STAGES);
                pass.keep();
            },
            [](rdg::PassContext&) {}
        );
        change.stage = TextureChange::Stage::Copied;
        change.frame = m_frame;
    }

    /** @brief Replace the texture of the owner. */
    void Textures::finish_change(Handle<TextureChange> handle) noexcept {
        const TextureChange change = m_changes.get(handle);
        TextureRecord&      record = m_textures.get(change.owner);
        if (record.texture) {
            retire(record.texture);
        }

        record.texture     = change.texture;
        record.first_mip   = change.first_mip;
        record.change      = {};
        record.has_changed = true;
        m_has_changed      = true;
        m_changes.destroy(handle);
    }

    void Textures::cancel_change(TextureRecord& record) noexcept {
        if (!record.change) {
            return;
        }

        // The uploader needs the texture until it reports the end.
        TextureChange& change = m_changes.get(record.change);
        if (change.stage == TextureChange::Stage::Uploading) {
            change.owner = {};
        } else {
            retire(change.texture);
            m_changes.destroy(record.change);
        }

        record.change = {};
    }

    void Textures::cancel_block(TextureRecord& record) noexcept {
        if (record.block) {
            m_uploader.cancel(record.block);
            record.block = {};
        }
    }

    /** @brief Destroy a texture when no material entry on the GPU leads to it any more. */
    void Textures::retire(rhi::TextureHandle texture) noexcept {
        if (m_retired.try_push_back({.texture = texture, .frame = m_frame}) == nullptr) {
            m_device.destroy(texture);
        }
    }

    bool Textures::take_changed() noexcept {
        return std::exchange(m_has_changed, false);
    }

    void Textures::clear_changed() noexcept {
        m_textures.for_each([](Handle<Texture>, TextureRecord& texture) { texture.has_changed = false; });
    }

} // namespace wmoge::render::detail
