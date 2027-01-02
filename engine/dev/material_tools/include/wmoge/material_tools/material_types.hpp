// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#pragma once

#include <wmoge/asset_tools/asset_type_registry.hpp>
#include <wmoge/cooking/asset_processor.hpp>
#include <wmoge/render/render_types.hpp>
#include <wmoge/serialization_tools/diagnostics.hpp>

#include <filesystem>
#include <memory>

namespace wmoge::material_tools {

    struct MaterialToolsDesc {
        /** @brief Passes whose shaders are compiled if the blend mode of a material uses them. */
        render::MaterialPasses passes =
            render::MaterialPass::GBuffer | render::MaterialPass::Forward | render::MaterialPass::Transparent;

        std::filesystem::path engine{}; ///< Folder with the engine shaders. Empty selects the one of this build.
        std::filesystem::path dxc{};    ///< Library or folder of the compiler. Empty searches the Vulkan SDK.
    };

    /** @brief Teaches the asset pipeline to cook materials, screen effects, decals and lens flares. Must outlive the registries that use it. */
    class MaterialTypes {
    public:
        explicit MaterialTypes(MaterialToolsDesc desc = {});
        ~MaterialTypes();

        MaterialTypes(const MaterialTypes&)            = delete;
        MaterialTypes& operator=(const MaterialTypes&) = delete;

        /** @brief Register `.wgmaterial`, `.wgmatinst`, `.wgscreenfx`, `.wgdecal` and `.wgflare`. Return false after reporting a conflict. */
        [[nodiscard]] bool add_to(
            asset_tools::AssetTypeRegistry&   types,
            cooking::ProcessorRegistry&       processors,
            serialization_tools::Diagnostics& diagnostics
        ) const;

    private:
        struct Impl;

        std::unique_ptr<Impl> m_impl;
    };

} // namespace wmoge::material_tools
