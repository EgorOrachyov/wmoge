// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/core/log.hpp>
#include <wmoge/io/path.hpp>
#include <wmoge/mesh_tools/mesh_compiler.hpp>
#include <wmoge/mesh_tools/mesh_import_source.generated.hpp>
#include <wmoge/mesh_tools/mesh_types.hpp>

#include <cctype>

namespace wmoge::mesh_tools {

    namespace {

        constinit LogCategory LOG_MESH_TOOLS{.name = "mesh_tools"};

        /** @brief Return a file name for an object, whose name can contain anything. */
        [[nodiscard]] std::string to_file_name(const std::string& name) {
            std::string result;
            for (const char symbol : name) {
                const auto value = static_cast<unsigned char>(symbol);
                result += std::isalnum(value) != 0 && value < 128 ? static_cast<char>(std::tolower(value)) : '_';
            }

            return result;
        }

        class MeshImporter final : public asset_tools::Importer {
        public:
            [[nodiscard]] StringView get_name() const override { return "wmoge.mesh"; }

            [[nodiscard]] const schema_tools::Description* get_settings_type() const override {
                return &schema_tools::description_of<MeshImport>();
            }

            [[nodiscard]] bool can_import(StringView extension) const override {
                return MeshFile::is_mesh_extension(extension);
            }

            [[nodiscard]] bool inspect(
                Span<const byte>                        source,
                StringView                              file_name,
                std::vector<asset_tools::ImportedPart>& out_parts,
                serialization_tools::Diagnostics&       diagnostics
            ) const override {
                MeshFile    file;
                std::string error;
                if (!file.read(source, io::get_extension(file_name), error)) {
                    diagnostics.add(0, {}, std::move(error));
                    return false;
                }

                for (const std::string& name : file.get_names()) {
                    out_parts.push_back({.part = name, .name = to_file_name(name), .type = "wmoge.render.Mesh"});
                }

                return true;
            }
        };

        class MeshProcessor final : public cooking::AssetProcessor {
        public:
            [[nodiscard]] u32 get_version() const override { return 2; }

            [[nodiscard]] bool cook(const cooking::AssetView& asset, cooking::CookContext& context) const override {
                if (asset.import == nullptr || asset.settings == nullptr) {
                    context.report("a mesh needs a source file and import settings");
                    return false;
                }

                const std::string& source = asset.import->source;
                std::vector<byte>  data;
                if (!context.read_file(source, data)) {
                    return false;
                }

                MeshFile     file;
                CompiledMesh mesh;
                std::string  error;
                if (!file.read(data, io::get_extension(source), error)
                    || !file.compile(
                        asset.import->part,
                        *static_cast<const MeshImport*>(asset.settings->data()),
                        mesh,
                        error
                    )) {
                    context.report(source + ": " + error);
                    return false;
                }

                for (const std::string& warning : mesh.warnings) {
                    WG_LOG_WARNING(LOG_MESH_TOOLS, "{}, object {}: {}", source, asset.import->part, warning);
                }

                for (std::vector<byte>& part : mesh.parts) {
                    context.add_part(std::move(part));
                }

                return context.set_description(reflection::ObjectView(mesh.desc));
            }
        };

    } // namespace

    struct MeshTypes::Impl {
        MeshImporter  importer;
        MeshProcessor processor;
    };

    MeshTypes::MeshTypes()
        : m_impl(std::make_unique<Impl>()) {}

    MeshTypes::~MeshTypes() = default;

    bool MeshTypes::add_to(
        asset_tools::AssetTypeRegistry&   types,
        asset_tools::ImporterRegistry&    importers,
        cooking::ProcessorRegistry&       processors,
        serialization_tools::Diagnostics& diagnostics
    ) const {
        return types.add<render::MeshSource>("wgmesh", diagnostics) && importers.add(m_impl->importer, diagnostics)
               && processors.add(schema_tools::description_of<render::MeshSource>(), m_impl->processor, diagnostics);
    }

} // namespace wmoge::mesh_tools
