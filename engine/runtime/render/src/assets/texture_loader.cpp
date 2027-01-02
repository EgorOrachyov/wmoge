// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "texture_loader_internal.hpp"

#include <wmoge/core/try.hpp>

namespace wmoge::render::detail {

    namespace {

        [[nodiscard]] Handle<Texture> get_handle(asset::RawHandle handle) noexcept {
            return asset::to_handle<Texture>(handle);
        }

    } // namespace

    asset::RawHandle TextureLoader::reserve(asset::AssetIndex asset) noexcept {
        const Handle<Texture> handle = m_textures.reserve_texture();
        if (!handle) {
            return {};
        }

        m_textures.get(handle).asset = asset;
        return asset::to_raw_handle(handle);
    }

    Status TextureLoader::prepare(const asset::LoadContext& load) noexcept {
        const auto& desc = load.get_description<TextureDesc>();
        if (!is_valid_texture(desc) || load.level > desc.base_mip) {
            return StatusCode::CorruptData;
        }

        const u32 first_mip = desc.base_mip - load.level;
        const u32 end_mip   = load.level == 0 ? desc.mips : first_mip + 1;
        if (load.part.size() != get_mips_size(desc, first_mip, end_mip)) {
            return StatusCode::CorruptData;
        }

        if (load.part.size() > MAX_TEXTURE_PART_SIZE) {
            return StatusCode::Unsupported;
        }

        m_textures.prepare_mips(get_handle(load.handle), load.part);
        return StatusCode::Ok;
    }

    Result<asset::LoadStep> TextureLoader::finish(const asset::LoadContext& load) noexcept {
        const auto&           desc   = load.get_description<TextureDesc>();
        const Handle<Texture> handle = get_handle(load.handle);
        m_textures.get(handle).desc  = desc;

        const auto is_done = m_textures.load_mips(handle, desc.base_mip - load.level, load.part);
        WG_TRY(is_done.status());
        return is_done.value() ? asset::LoadStep::Done : asset::LoadStep::Pending;
    }

    u64 TextureLoader::get_memory_size(asset::RawHandle handle) const noexcept {
        return m_textures.get_memory_size(get_handle(handle));
    }

    void TextureLoader::trim(asset::RawHandle handle, u32 level) noexcept {
        m_textures.trim_mips(get_handle(handle), m_textures.get(get_handle(handle)).desc.base_mip - level);
    }

    void TextureLoader::unload(asset::RawHandle handle) noexcept {
        m_textures.clear_texture(get_handle(handle));
    }

    void TextureLoader::free_slot(asset::RawHandle handle) noexcept {
        m_textures.free_texture(get_handle(handle));
    }

} // namespace wmoge::render::detail
