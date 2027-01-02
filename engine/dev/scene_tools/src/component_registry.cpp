// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/scene_tools/component_registry.hpp>
#include <wmoge/simulation/components_source.generated.hpp>

namespace wmoge::scene_tools {

    bool ComponentRegistry::add(const schema_tools::Description& type, serialization_tools::Diagnostics& diagnostics) {
        const std::string name(type.name);
        if (type.kind != "component") {
            diagnostics.add(0, {}, name + " is not a component");
            return false;
        }

        if (!m_types.emplace(name, &type).second) {
            diagnostics.add(0, {}, "the component " + name + " is registered twice");
            return false;
        }

        return true;
    }

    bool ComponentRegistry::add_engine_components(serialization_tools::Diagnostics& diagnostics) {
        return add<simulation::Camera>(diagnostics) && add<simulation::DecalSource>(diagnostics)
               && add<simulation::FakeLightSource>(diagnostics) && add<simulation::FlareSource>(diagnostics)
               && add<simulation::Lifetime>(diagnostics) && add<simulation::LightSource>(diagnostics)
               && add<simulation::MeshRendererSource>(diagnostics)
               && add<simulation::PostProcessVolumeSource>(diagnostics)
               && add<simulation::ProbeVolumeSource>(diagnostics) && add<simulation::ReflectionProbeSource>(diagnostics)
               && add<simulation::FogVolume>(diagnostics);
    }

    const schema_tools::Description* ComponentRegistry::find(StringView name) const noexcept {
        const auto it = m_types.find(name);
        return it != m_types.end() ? it->second : nullptr;
    }

} // namespace wmoge::scene_tools
