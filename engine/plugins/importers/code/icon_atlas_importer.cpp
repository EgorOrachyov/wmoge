/**********************************************************************************/
/* Wmoge game engine                                                              */
/* Available at github https://github.com/EgorOrachyov/wmoge                      */
/**********************************************************************************/
/* MIT License                                                                    */
/*                                                                                */
/* Copyright (c) 2023 Egor Orachyov                                               */
/*                                                                                */
/* Permission is hereby granted, free of charge, to any person obtaining a copy   */
/* of this software and associated documentation files (the "Software"), to deal  */
/* in the Software without restriction, including without limitation the rights   */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell      */
/* copies of the Software, and to permit persons to whom the Software is          */
/* furnished to do so, subject to the following conditions:                       */
/*                                                                                */
/* The above copyright notice and this permission notice shall be included in all */
/* copies or substantial portions of the Software.                                */
/*                                                                                */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR     */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,       */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE    */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER         */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,  */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE  */
/* SOFTWARE.                                                                      */
/**********************************************************************************/

#include "icon_atlas_importer.hpp"

#include "asset/asset_manager.hpp"
#include "asset/asset_native_loader.hpp"
#include "core/ioc_container.hpp"
#include "io/tree_yaml.hpp"
#include "profiler/profiler_cpu.hpp"
#include "render/icon/icon.hpp"
#include "render/icon/icon_file.hpp"
#include "render/texture/texture_builder.hpp"
#include "render/texture/texture_loader.hpp"
#include "render/texture/texture_manager.hpp"

namespace wmoge {

    Status IconAtlasImporter::get_file_extensions(std::vector<std::string>& extensions) {
        extensions = {"icon_atlas"};
        return WG_OK;
    }

    Status IconAtlasImporter::get_import_presets(const std::string& path, std::vector<AssetImportPreset>& presets) {
        auto& preset    = presets.emplace_back();
        preset.name     = "default";
        preset.settings = make_ref<AssetImportSettings>();
        return WG_OK;
    }

    Status IconAtlasImporter::collect_dependencies(AssetImportContext& context, const std::string& path, const Ref<AssetImportSettings>& settings) {
        return WG_OK;
    }

    Status IconAtlasImporter::import(AssetImportContext& context, const std::string& path, const Ref<AssetImportSettings>& settings) {
        WG_PROFILE_CPU_ASSET("IconAtlasImporter::import");

        IconAtlasFile atlas_file;
        WG_CHECKED(io_yaml_tree_read_desc(context.get_io_context(), context.get_file_system(), path, atlas_file));

        auto ioc             = context.get_ioc_container();
        auto texture_manager = ioc->resolve_value<TextureManager>();

        const std::filesystem::path asset_path  = path;
        const std::filesystem::path folder_path = asset_path.parent_path();

        IconAtlasDesc     atlas_desc;
        std::vector<UUID> deps_ids;

        for (const auto& icon : atlas_file.icons) {
            const std::string icon_path = (folder_path / icon.image).string();
            const std::string icon_tag  = path + "." + icon.name.str();

            Ref<Image> icon_image = make_ref<Image>();
            if (!icon_image->load(context.get_file_system(), icon_path, atlas_file.channels)) {
                WG_LOG_ERROR("failed to load icon image " << icon.image);
                return StatusCode::Error;
            }

            if (atlas_file.transparent) {
                icon_image->replace(atlas_file.background, Color4f{0, 0, 0, 0});
            }

            TextureBuilder builder(icon_tag, texture_manager);
            builder
                    .set_image(icon_image, atlas_file.format)
                    .set_resize(TexResizeParams())
                    .set_swizz(GfxTexSwizz::None)
                    .set_sampler(DefaultSampler::Linear)
                    .set_compression(atlas_file.compression)
                    .set_flags({TextureFlag::Pooled, TextureFlag::FromDisk});

            TextureDesc texture_desc;
            if (!builder.build_desc_2d(texture_desc)) {
                WG_LOG_ERROR("failed to build texture for " << icon.image << " of " << path);
                return StatusCode::Error;
            }

            const UUID page_uuid = context.alloc_asset_uuid(icon_tag);
            deps_ids.push_back(page_uuid);

            Ref<Texture2d> page_texture = make_ref<Texture2d>(std::move(texture_desc));
            page_texture->set_id(page_uuid);

            AssetImportAssetInfo page_asset;
            page_asset.uuid   = page_uuid;
            page_asset.path   = icon_tag;
            page_asset.flags  = {AssetFlag::Hidden};
            page_asset.cls    = Texture2d::get_class_static();
            page_asset.loader = Texture2dLoader::get_class_static();
            page_asset.artifacts.push_back(AssetImportArtifactInfo{icon_tag, page_texture});

            context.add_child_asset(std::move(page_asset));
            context.add_source(icon_path);

            IconAtlasPage page;
            page.texture = page_texture;
            page.source_images.push_back(icon_image);

            IconInfo info;
            info.name    = icon.name;
            info.id      = static_cast<int>(atlas_desc.icons.size());
            info.page_id = static_cast<int>(atlas_desc.pages.size());
            info.uv_pos  = icon.uv_pos;
            info.uv_size = icon.uv_size;
            info.tint    = icon.tint;
            info.pixels  = icon.uv_size * icon_image->get_sizef();

            atlas_desc.icons_map[icon.name] = info.id;
            atlas_desc.icons.push_back(std::move(info));
            atlas_desc.pages.push_back(std::move(page));
        }

        const UUID atlas_uuid = context.alloc_asset_uuid(path);

        Ref<IconAtlas> atlas = make_ref<IconAtlas>();
        atlas->set_id(atlas_uuid);
        atlas->set_desc(std::move(atlas_desc));

        AssetImportAssetInfo atlas_asset;
        atlas_asset.uuid   = atlas_uuid;
        atlas_asset.path   = path;
        atlas_asset.deps   = deps_ids;
        atlas_asset.cls    = IconAtlas::get_class_static();
        atlas_asset.loader = AssetNativeLoader::get_class_static();
        atlas_asset.artifacts.push_back(AssetImportArtifactInfo{path, atlas});

        context.set_main_asset(std::move(atlas_asset));
        context.add_source(path);

        return WG_OK;
    }

}// namespace wmoge