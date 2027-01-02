// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/io/path.hpp>
#include <wmoge/render/texture_source.generated.hpp>
#include <wmoge/texture_tools/texture_compiler.hpp>
#include <wmoge/texture_tools/texture_import_source.generated.hpp>
#include <wmoge/texture_tools/texture_types.hpp>

namespace wmoge::texture_tools {

    namespace {

        class TextureImporter final : public asset_tools::Importer {
        public:
            [[nodiscard]] StringView get_name() const override { return "wmoge.texture"; }

            [[nodiscard]] const schema_tools::Description* get_settings_type() const override {
                return &schema_tools::description_of<TextureImport>();
            }

            [[nodiscard]] bool can_import(StringView extension) const override { return is_image_extension(extension); }

            [[nodiscard]] bool inspect(
                Span<const byte>                        source,
                StringView                              file_name,
                std::vector<asset_tools::ImportedPart>& out_parts,
                serialization_tools::Diagnostics&       diagnostics
            ) const override {
                Image       image;
                std::string error;
                if (!read_image(source, io::get_extension(file_name), image, error)) {
                    diagnostics.add(0, {}, std::move(error));
                    return false;
                }

                const std::string name(file_name);
                out_parts.push_back({.name = name.substr(0, name.rfind('.')), .type = "wmoge.render.Texture"});
                return true;
            }
        };

        class TextureProcessor final : public cooking::AssetProcessor {
        public:
            [[nodiscard]] u32 get_version() const override { return 2; }

            [[nodiscard]] bool cook(const cooking::AssetView& asset, cooking::CookContext& context) const override {
                if (asset.import == nullptr || asset.settings == nullptr) {
                    context.report("a texture needs a source image and import settings");
                    return false;
                }

                const std::string& source = asset.import->source;
                std::vector<byte>  file;
                if (!context.read_file(source, file)) {
                    return false;
                }

                Image           image;
                CompiledTexture texture;
                std::string     error;
                if (!read_image(file, io::get_extension(source), image, error)
                    || !compile_texture(
                        std::move(image),
                        *static_cast<const TextureImport*>(asset.settings->data()),
                        texture,
                        error
                    )) {
                    context.report(source + ": " + error);
                    return false;
                }

                for (std::vector<byte>& part : texture.parts) {
                    context.add_part(std::move(part));
                }

                return context.set_description(reflection::ObjectView(texture.desc));
            }
        };

    } // namespace

    struct TextureTypes::Impl {
        TextureImporter  importer;
        TextureProcessor processor;
    };

    TextureTypes::TextureTypes()
        : m_impl(std::make_unique<Impl>()) {}

    TextureTypes::~TextureTypes() = default;

    bool TextureTypes::add_to(
        asset_tools::AssetTypeRegistry&   types,
        asset_tools::ImporterRegistry&    importers,
        cooking::ProcessorRegistry&       processors,
        serialization_tools::Diagnostics& diagnostics
    ) const {
        return types.add<render::TextureSource>("wgtexture", diagnostics)
               && importers.add(m_impl->importer, diagnostics)
               && processors.add(schema_tools::description_of<render::TextureSource>(), m_impl->processor, diagnostics);
    }

} // namespace wmoge::texture_tools
