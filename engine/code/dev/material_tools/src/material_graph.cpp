// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/material_tools/material_graph.hpp>

#include <algorithm>
#include <cmath>
#include <set>

namespace wmoge::material_tools {

    namespace {

        [[nodiscard]] GraphDomain make_domain() {
            GraphDomain domain;
            domain.nodes = {
                {.name = "parameter", .code = "get_material_parameter$n(input, $s)", .slot = GraphSlotKind::Parameter},
                {.name   = "texture",
                 .code   = "sample_material_texture(input, $s, $0)",
                 .size   = 4,
                 .inputs = {{"uv", 2, "input.uv"}},
                 .slot   = GraphSlotKind::Texture},
                {.name   = "normal_map",
                 .code   = "apply_normal_map(input, sample_material_texture(input, $s, $0).xy, $1)",
                 .size   = 3,
                 .inputs = {{"uv", 2, "input.uv"}, {"strength", 1, "1.0"}},
                 .slot   = GraphSlotKind::NormalMap},
                {.name = "uv", .code = "input.uv", .size = 2},
                {.name = "uv2", .code = "input.uv2", .size = 2},
                {.name = "vertex_color", .code = "input.color", .size = 4},
                {.name = "position", .code = "input.position", .size = 3},
                {.name = "normal", .code = "input.normal", .size = 3},
                {.name = "time", .code = "input.time", .size = 1},
                {.name = "custom", .code = "input.custom", .size = 4},
                {.name = "particle_color", .code = "input.particle_color", .size = 4},
                {.name = "particle_age", .code = "input.particle_age", .size = 1},
            };
            domain.outputs = {
                {"base_color", 3, "surface.base_color = saturate($0);"},
                {"roughness", 1, "surface.roughness = saturate($0);"},
                {"normal", 3, "surface.normal = normalize($0);"},
                {"metallic", 1, "surface.metallic = saturate($0);"},
                {"emission", 3, "surface.emission = max($0, 0.0);"},
                {"specular", 1, "surface.specular = saturate($0);"},
                {"occlusion", 1, "surface.occlusion = saturate($0);"},
                {"opacity", 1, "surface.opacity = saturate($0);"},
                {"custom", 2, "surface.custom = $0;"},
            };

            // Passes without a graph read the cutout from the last parameter and the last texture.
            domain.max_parameter_values = 62;
            domain.max_textures         = 15;
            return domain;
        }

    } // namespace

    const GraphDomain& get_material_domain() {
        static const GraphDomain s_domain = make_domain();
        return s_domain;
    }

    GraphSlots get_slots(const render::MaterialSource& material) {
        GraphSlots slots;
        for (const render::MaterialParameterSource& parameter : material.parameters) {
            slots.parameters.push_back({.name = parameter.name, .size = static_cast<u32>(parameter.value.size())});
        }

        for (const render::MaterialTextureSlotSource& texture : material.textures) {
            slots.textures.push_back({.name = texture.name, .use = texture.use});
        }

        return slots;
    }

    bool generate_material(
        const render::MaterialSource&     material,
        serialization_tools::Diagnostics& diagnostics,
        std::string&                      out_code
    ) {
        const GraphSlots   slots    = get_slots(material);
        const GraphDomain& domain   = get_material_domain();
        bool               is_valid = check_slots(slots, domain, diagnostics);
        if (material.blend == render::BlendMode::Cutout && !material.cutout_texture) {
            diagnostics.add(0, "cutout_texture", "a material with the blend mode 'Cutout' needs a cutout texture");
            is_valid = false;
        }

        GraphCode code;
        if (!compile_graph(material.graph, slots, domain, diagnostics, code) || !is_valid) {
            return false;
        }

        out_code = "#pragma once\n\n#include \"surface.hlsl\"\n\nSurface get_surface(SurfaceInput input) {\n"
                   "Surface surface = make_surface(input);\n"
                   + code.statements + "return surface;\n}\n";
        return true;
    }

    bool check_instance(
        const render::MaterialInstanceSource& instance,
        const render::MaterialSource&         parent,
        serialization_tools::Diagnostics&     diagnostics
    ) {
        const usize           problem_count = diagnostics.items.size();
        std::set<std::string> names;
        for (usize i = 0; i < instance.parameters.size(); ++i) {
            const render::ParameterOverrideSource& changed = instance.parameters[i];
            const std::string                      path    = "parameters[" + std::to_string(i) + "]";
            const auto                             known =
                std::ranges::find(parent.parameters, changed.name, &render::MaterialParameterSource::name);
            if (known == parent.parameters.end()) {
                diagnostics.add(0, path, "the parent has no parameter '" + changed.name + "'");
            } else if (known->value.size() != changed.value.size()) {
                diagnostics.add(
                    0,
                    path,
                    "the parameter '" + changed.name + "' has " + std::to_string(known->value.size()) + " numbers, not "
                        + std::to_string(changed.value.size())
                );
            }

            if (!names.insert(changed.name).second) {
                diagnostics.add(0, path, "the parameter '" + changed.name + "' is changed twice");
            }
        }

        names.clear();
        for (usize i = 0; i < instance.textures.size(); ++i) {
            const std::string& name = instance.textures[i].name;
            const std::string  path = "textures[" + std::to_string(i) + "]";
            if (std::ranges::find(parent.textures, name, &render::MaterialTextureSlotSource::name)
                == parent.textures.end()) {
                diagnostics.add(0, path, "the parent has no texture slot '" + name + "'");
            }

            if (!names.insert(name).second) {
                diagnostics.add(0, path, "the texture slot '" + name + "' is changed twice");
            }
        }

        if (instance.cutout_texture && parent.blend != render::BlendMode::Cutout) {
            diagnostics.add(0, "cutout_texture", "the parent does not have the blend mode 'Cutout'");
        }

        return diagnostics.items.size() == problem_count;
    }

} // namespace wmoge::material_tools
