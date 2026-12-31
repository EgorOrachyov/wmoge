// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/scene_tools/scene_types.hpp>

#include "scene_format_internal.hpp"
#include "scene_processor_internal.hpp"

#include <wmoge/world/scene_data_source.generated.hpp>

namespace wmoge::scene_tools {

    struct SceneTypes::Impl {
        explicit Impl(const ComponentRegistry& components) noexcept
            : scene(SceneFileKind::Scene, components),
              region(SceneFileKind::Region, components),
              prefab(SceneFileKind::Prefab, components),
              processor(components) {}

        detail::SceneFormat    scene;
        detail::SceneFormat    region;
        detail::SceneFormat    prefab;
        detail::SceneProcessor processor;
    };

    SceneTypes::SceneTypes(const ComponentRegistry& components)
        : m_impl(std::make_unique<Impl>(components)) {}

    SceneTypes::~SceneTypes() = default;

    bool SceneTypes::add_to(
        asset_tools::AssetTypeRegistry&   types,
        cooking::ProcessorRegistry&       processors,
        serialization_tools::Diagnostics& diagnostics
    ) const {
        using schema_tools::description_of;
        return types.add<world::SceneSource>("wgscene", diagnostics, &m_impl->scene)
               && types.add<world::RegionSource>("wgregion", diagnostics, &m_impl->region)
               && types.add<world::PrefabSource>("wgprefab", diagnostics, &m_impl->prefab)
               && processors.add(description_of<world::SceneSource>(), m_impl->processor, diagnostics)
               && processors.add(description_of<world::RegionSource>(), m_impl->processor, diagnostics)
               && processors.add(description_of<world::PrefabSource>(), m_impl->processor, diagnostics);
    }

} // namespace wmoge::scene_tools
