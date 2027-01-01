// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/engine/shaders/material_forward_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/material_gbuffer_vs_ps.generated.hpp>
#include <wmoge/engine/shaders/material_transparent_vs_ps.generated.hpp>
#include <wmoge/material_tools/material_graph.hpp>
#include <wmoge/material_tools/material_types.hpp>
#include <wmoge/render/effects_source.generated.hpp>
#include <wmoge/shader_tools/template_compiler.hpp>

#include <algorithm>
#include <mutex>

namespace wmoge::material_tools {

    namespace {

        using render::BlendMode;
        using render::MaterialInstanceSource;
        using render::MaterialPass;
        using render::MaterialSource;
        using shader_tools::TemplatePass;

        /** @brief File of the engine that holds the code of a graph. */
        constexpr const char* REPLACED_FILE = "engine_material.hlsl";

        /** @brief Compiler with the engine shaders, which is opened by the first user. */
        class EngineShaders {
        public:
            explicit EngineShaders(const MaterialToolsDesc& desc)
                : m_folder(desc.engine.empty() ? std::filesystem::path(WG_ENGINE_FOLDER) : desc.engine),
                  m_dxc(desc.dxc) {}

            [[nodiscard]] const shader_tools::TemplateCompiler& get(std::string& out_error) const {
                std::call_once(m_once, [&] { open(); });
                out_error = m_error;
                return m_compiler;
            }

        private:
            void open() const {
                shader_tools::TemplateOptions options{
                    .name                = "engine",
                    .generated           = m_folder / "generated",
                    .inputs              = {},
                    .include_directories = {m_folder / "shaders"},
                    .dxc                 = m_dxc,
                };
                std::error_code error;
                for (std::filesystem::directory_iterator it(m_folder / "shaders", error), end; it != end && !error;
                     it.increment(error)) {
                    if (it->path().extension() == ".yaml") {
                        options.inputs.push_back(it->path());
                    }
                }

                std::ranges::sort(options.inputs);
                m_error = error ? "cannot read the engine shaders: " + error.message() : m_compiler.open(options);
            }

        private:
            std::filesystem::path                  m_folder;
            std::filesystem::path                  m_dxc;
            mutable std::once_flag                 m_once;
            mutable shader_tools::TemplateCompiler m_compiler;
            mutable std::string                    m_error;
        };

        class MaterialProcessor final : public cooking::AssetProcessor {
        public:
            explicit MaterialProcessor(const MaterialToolsDesc& desc)
                : m_passes(desc.passes),
                  m_shaders(desc) {}

            /** @brief The engine shaders are an input of every material. */
            [[nodiscard]] u32 get_version() const override {
                constexpr u64 VERSION = 1;
                std::string   error;
                const u64     hash = m_shaders.get(error).get_hash() + (u64{m_passes.bits()} << 32) + VERSION;
                return static_cast<u32>(hash ^ (hash >> 32));
            }

            [[nodiscard]] bool cook(const cooking::AssetView& asset, cooking::CookContext& context) const override {
                const auto& material = *static_cast<const MaterialSource*>(asset.data.data());
                std::string code;
                if (!generate_material(material, context.get_diagnostics(), code)) {
                    return false;
                }

                std::string                           library;
                std::string                           error;
                const shader_tools::TemplateCompiler& compiler = m_shaders.get(error);
                if (error.empty()) {
                    error = compiler.compile(REPLACED_FILE, code, get_passes(material), library);
                }

                if (!error.empty()) {
                    // A mistake in the generated code is one of the generator, so show what it wrote.
                    const bool is_generated = error.find(REPLACED_FILE) != std::string::npos;
                    context.report("cannot compile the shaders: " + error + (is_generated ? "\n" + code : ""));
                    return false;
                }

                const auto bytes = std::as_bytes(Span<const char>(library));
                context.add_part({bytes.begin(), bytes.end()});
                return context.set_description(asset.data);
            }

        private:
            [[nodiscard]] std::vector<TemplatePass> get_passes(const MaterialSource& material) const {
                namespace forward     = shaders::material_forward_vs_ps;
                namespace gbuffer     = shaders::material_gbuffer_vs_ps;
                namespace transparent = shaders::material_transparent_vs_ps;

                std::vector<TemplatePass> passes;
                const bool                is_transparent =
                    material.blend == BlendMode::Transparent || material.blend == BlendMode::Additive;
                if (!is_transparent && m_passes.has(MaterialPass::Forward)) {
                    passes.push_back({
                        .shader = "material_forward_vs_ps",
                        .pass   = "forward",
                        .option_index =
                            forward::get_forward_variant({.shading = static_cast<forward::Shading>(material.shading)}),
                    });
                }

                if (!is_transparent && m_passes.has(MaterialPass::GBuffer)) {
                    passes.push_back({
                        .shader       = "material_gbuffer_vs_ps",
                        .pass         = "gbuffer",
                        .option_index = gbuffer::get_gbuffer_variant({
                            .shading   = static_cast<gbuffer::Shading>(material.shading),
                            .is_cutout = material.blend == BlendMode::Cutout,
                        }),
                    });
                }

                if (is_transparent && m_passes.has(MaterialPass::Transparent)) {
                    passes.push_back({
                        .shader       = "material_transparent_vs_ps",
                        .pass         = "transparent",
                        .option_index = transparent::get_transparent_variant(
                            {.shading = static_cast<transparent::Shading>(material.shading)}
                        ),
                    });
                }

                return passes;
            }

        private:
            render::MaterialPasses m_passes;
            EngineShaders          m_shaders;
        };

        class MaterialInstanceProcessor final : public cooking::AssetProcessor {
        public:
            [[nodiscard]] u32 get_version() const override { return 1; }

            [[nodiscard]] bool
            declare(const cooking::AssetView& asset, cooking::DeclareContext& context) const override {
                return find_parent(asset, context) != nullptr;
            }

            [[nodiscard]] bool cook(const cooking::AssetView& asset, cooking::CookContext& context) const override {
                const MaterialSource* const parent = find_parent(asset, context);
                return parent != nullptr && check_instance(get(asset), *parent, context.get_diagnostics())
                       && context.set_description(asset.data);
            }

        private:
            [[nodiscard]] static const MaterialInstanceSource& get(const cooking::AssetView& asset) {
                return *static_cast<const MaterialInstanceSource*>(asset.data.data());
            }

            [[nodiscard]] static const cooking::AssetView*
            find_document(cooking::DeclareContext& context, asset::AssetId id) {
                return context.add_document(id);
            }

            [[nodiscard]] static const cooking::AssetView*
            find_document(cooking::CookContext& context, asset::AssetId id) {
                return context.find_document(id);
            }

            /** @brief Return the parent, or null after reporting that it is missing. */
            template<typename C>
            [[nodiscard]] static const MaterialSource* find_parent(const cooking::AssetView& asset, C& context) {
                const cooking::AssetView* const parent =
                    find_document(context, asset::AssetId(get(asset).parent.uuid()));
                if (parent == nullptr) {
                    return nullptr;
                }

                if (&parent->data.type() != &schema_tools::description_of<MaterialSource>()) {
                    context.get_diagnostics().add(0, "parent", "the parent is not a material");
                    return nullptr;
                }

                return static_cast<const MaterialSource*>(parent->data.data());
            }
        };

    } // namespace

    struct MaterialTypes::Impl {
        explicit Impl(const MaterialToolsDesc& desc)
            : material(desc) {}

        MaterialProcessor         material;
        MaterialInstanceProcessor instance;
    };

    MaterialTypes::MaterialTypes(MaterialToolsDesc desc)
        : m_impl(std::make_unique<Impl>(desc)) {}

    MaterialTypes::~MaterialTypes() = default;

    bool MaterialTypes::add_to(
        asset_tools::AssetTypeRegistry&   types,
        cooking::ProcessorRegistry&       processors,
        serialization_tools::Diagnostics& diagnostics
    ) const {
        return types.add<MaterialSource>("wgmaterial", diagnostics)
               && types.add<MaterialInstanceSource>("wgmatinst", diagnostics)
               && types.add<render::DecalSource>("wgdecal", diagnostics)
               && types.add<render::LensFlareSource>("wgflare", diagnostics)
               && processors.add(schema_tools::description_of<MaterialSource>(), m_impl->material, diagnostics)
               && processors.add(schema_tools::description_of<MaterialInstanceSource>(), m_impl->instance, diagnostics);
    }

} // namespace wmoge::material_tools
