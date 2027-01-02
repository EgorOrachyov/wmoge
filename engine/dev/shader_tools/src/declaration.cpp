// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "casing_internal.hpp"
#include "declaration_internal.hpp"
#include "files_internal.hpp"

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/span.hpp>

#include <algorithm>
#include <charconv>
#include <set>

namespace wmoge::shader_tools {

    namespace {

        constexpr u32 DEFAULT_MAX_VARIANTS = 128;

        /** @brief Limits of one pass, which keep the variant table small even if most of it is excluded. */
        constexpr u32 MAX_OPTION_COMBINATIONS = 65'536;

        constexpr ValueType VALUE_TYPES[] = {
            {.name = "float", .hlsl = "float", .cpp = "f32", .size = 4, .is_scalar = true},
            {.name = "int", .hlsl = "int", .cpp = "i32", .size = 4, .is_scalar = true},
            {.name = "uint", .hlsl = "uint", .cpp = "u32", .size = 4, .is_scalar = true},
            {.name = "float2", .hlsl = "float2", .cpp = "::wmoge::Vec2", .size = 8, .is_scalar = false},
            {.name = "float3", .hlsl = "float3", .cpp = "::wmoge::Vec3", .size = 12, .is_scalar = false},
            {.name = "float4", .hlsl = "float4", .cpp = "::wmoge::Vec4", .size = 16, .is_scalar = false},
            {.name = "int2", .hlsl = "int2", .cpp = "::wmoge::Vec2i", .size = 8, .is_scalar = false},
            {.name = "int3", .hlsl = "int3", .cpp = "::wmoge::Vec3i", .size = 12, .is_scalar = false},
            {.name = "int4", .hlsl = "int4", .cpp = "::wmoge::Vec4i", .size = 16, .is_scalar = false},
            {.name = "uint2", .hlsl = "uint2", .cpp = "::wmoge::Vec2u", .size = 8, .is_scalar = false},
            {.name = "uint3", .hlsl = "uint3", .cpp = "::wmoge::Vec3u", .size = 12, .is_scalar = false},
            {.name = "uint4", .hlsl = "uint4", .cpp = "::wmoge::Vec4u", .size = 16, .is_scalar = false},
            {.name = "float3x3", .hlsl = "row_major float3x3", .cpp = "::wmoge::Mat3", .size = 36, .is_scalar = false},
            {.name      = "float3x4",
             .hlsl      = "row_major float3x4",
             .cpp       = "::wmoge::Affine3",
             .size      = 48,
             .is_scalar = false},
            {.name = "float4x4", .hlsl = "row_major float4x4", .cpp = "::wmoge::Mat4", .size = 64, .is_scalar = false},
            {.name = "TextureIndex", .hlsl = "uint", .cpp = "rhi::TextureIndex", .size = 4, .is_scalar = false},
            {.name = "SamplerIndex", .hlsl = "uint", .cpp = "rhi::SamplerIndex", .size = 4, .is_scalar = false},
        };

        struct ResourceType {
            std::string_view name;
            rhi::BindingType binding       = rhi::BindingType::SampledTexture;
            bool             has_element   = false;
            bool             takes_structs = false;
        };

        constexpr ResourceType RESOURCE_TYPES[] = {
            {"Texture2D", rhi::BindingType::SampledTexture, true, false},
            {"Texture2DArray", rhi::BindingType::SampledTexture, true, false},
            {"Texture3D", rhi::BindingType::SampledTexture, true, false},
            {"TextureCube", rhi::BindingType::SampledTexture, true, false},
            {"TextureCubeArray", rhi::BindingType::SampledTexture, true, false},
            {"RWTexture2D", rhi::BindingType::WritableTexture, true, false},
            {"RWTexture2DArray", rhi::BindingType::WritableTexture, true, false},
            {"RWTexture3D", rhi::BindingType::WritableTexture, true, false},
            {"StructuredBuffer", rhi::BindingType::Buffer, true, true},
            {"ByteAddressBuffer", rhi::BindingType::Buffer, false, false},
            {"RWStructuredBuffer", rhi::BindingType::WritableBuffer, true, true},
            {"RWByteAddressBuffer", rhi::BindingType::WritableBuffer, false, false},
            {"SamplerState", rhi::BindingType::Sampler, false, false},
            {"SamplerComparisonState", rhi::BindingType::Sampler, false, false},
        };

        /** @brief Texel formats that DXC and the RHI have in common. */
        constexpr std::string_view TEXEL_FORMATS[] = {
            "r8",      "rg8",      "rgba8", "r16f",    "rg16f",   "rgba16f", "r32f",       "rg32f",
            "rgba32f", "r8ui",     "rg8ui", "rgba8ui", "r16ui",   "rg16ui",  "rgba16ui",   "r32ui",
            "rg32ui",  "rgba32ui", "r32i",  "rg32i",   "rgba32i", "rgb10a2", "r11g11b10f",
        };

        /** @brief Names that cannot appear in the generated C++ code. HLSL keywords fail in DXC. */
        constexpr std::string_view RESERVED_NAMES[] = {
            "alignas",  "alignof",  "and",      "asm",     "auto",      "bool",   "break",     "case",
            "catch",    "char",     "class",    "compl",   "concept",   "const",  "constexpr", "continue",
            "decltype", "default",  "delete",   "do",      "double",    "else",   "enum",      "explicit",
            "export",   "extern",   "false",    "float",   "for",       "friend", "goto",      "if",
            "inline",   "int",      "long",     "mutable", "namespace", "new",    "noexcept",  "not",
            "nullptr",  "operator", "or",       "private", "protected", "public", "register",  "requires",
            "return",   "rhi",      "shader",   "short",   "signed",    "sizeof", "static",    "struct",
            "switch",   "template", "this",     "throw",   "true",      "try",    "typedef",   "typeid",
            "typename", "union",    "unsigned", "using",   "virtual",   "void",   "volatile",  "while",
            "xor",      "wmoge",    "shaders",
        };

        [[nodiscard]] bool is_identifier(std::string_view name) {
            const auto is_letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
            return !name.empty() && is_letter(name[0]) && name[0] != '_' && name.find("__") == std::string_view::npos
                   && std::all_of(
                       name.begin(),
                       name.end(),
                       [&](char c) { return is_letter(c) || (c >= '0' && c <= '9'); }
                   )
                   && std::find(std::begin(RESERVED_NAMES), std::end(RESERVED_NAMES), name) == std::end(RESERVED_NAMES);
        }

        [[nodiscard]] bool parse_number(std::string_view text, u32& out_value) {
            const auto result = std::from_chars(text.data(), text.data() + text.size(), out_value);
            return result.ec == std::errc{} && result.ptr == text.data() + text.size();
        }

        /** @brief Reads one file and keeps the first error. Includes must already be loaded. */
        class Parser {
        public:
            Parser(const ShaderSet& loaded, ShaderDecl& shader)
                : m_loaded(loaded),
                  m_shader(shader),
                  m_file(to_utf8(shader.path)) {}

            [[nodiscard]] std::string parse(const yaml::Node& root) {
                static constexpr std::string_view SECTIONS[] =
                    {"shader", "include", "structs", "constants", "bindings", "options", "passes"};
                for (const yaml::Node& section : root.children) {
                    if (std::find(std::begin(SECTIONS), std::end(SECTIONS), section.key) == std::end(SECTIONS)) {
                        fail(section, "unknown section '" + section.key + "'");
                    }
                }

                const auto visit = [&](std::string_view name, auto method) {
                    if (const yaml::Node* const node = root.find(name); node != nullptr && m_error.empty()) {
                        (this->*method)(*node);
                    }
                };
                visit("include", &Parser::parse_includes);
                visit("structs", &Parser::parse_structs);
                visit("constants", &Parser::parse_constants);
                visit("bindings", &Parser::parse_bindings);
                visit("options", &Parser::parse_options);
                visit("passes", &Parser::parse_passes);
                if (m_error.empty()) {
                    m_shader.interface_hash = compute_interface_hash();
                }

                return m_error;
            }

        private:
            void fail(const yaml::Node& node, const std::string& message) {
                if (m_error.empty()) {
                    m_error = make_error(m_file, node.line, message);
                }
            }

            bool expect(const yaml::Node& node, yaml::Kind kind) {
                if (node.kind != kind) {
                    const char* const names[] = {"a value", "a list", "a map"};
                    fail(node, "expected " + std::string(names[static_cast<usize>(kind)]) + " for '" + node.key + "'");
                    return false;
                }

                return m_error.empty();
            }

            /** @brief Check a new global name of the generated files. */
            bool add_name(const yaml::Node& node, const std::string& name) {
                if (!is_identifier(name)) {
                    fail(node, "'" + name + "' is not a valid name");
                } else if (find_value_type(name) != nullptr || !m_names.insert(name).second) {
                    fail(node, "the name '" + name + "' is already in use");
                }

                return m_error.empty();
            }

            void parse_includes(const yaml::Node& node) {
                if (!expect(node, yaml::Kind::List)) {
                    return;
                }

                for (const yaml::Node& child : node.children) {
                    const auto included = m_loaded.find(from_utf8(child.value).stem().string());
                    if (included == m_loaded.end()) {
                        fail(child, "missing include " + child.value);
                        return;
                    }

                    const ShaderDecl& other = included->second;
                    const bool        has_set2 =
                        std::any_of(other.bindings.begin(), other.bindings.end(), [](const BindingDecl& decl) {
                            return decl.binding.set != 1;
                        });
                    if (!other.constants.empty() || has_set2 || !other.options.empty() || !other.passes.empty()) {
                        fail(child, "an included declaration can only contain structs and set1: " + child.value);
                        return;
                    }

                    m_shader.includes.push_back(other.name);
                    add_included_structs(child, other);
                    add_included_bindings(child, other);
                }
            }

            /** @brief Two paths to the same included set are fine. */
            void add_included_bindings(const yaml::Node& node, const ShaderDecl& shader) {
                if (shader.bindings.empty() || !m_error.empty()) {
                    return;
                }

                if (!m_shader.bindings.empty()) {
                    if (m_shader.bindings.front().name != shader.bindings.front().name) {
                        fail(node, "only one included declaration can contain set1");
                    }

                    return;
                }

                for (const BindingDecl& decl : shader.bindings) {
                    if (add_name(node, decl.name)) {
                        m_shader.bindings.push_back(decl);
                        m_shader.bindings.back().is_included = true;
                    }
                }
            }

            /** @brief Two paths to the same included file are fine. Different structs of one name are not. */
            void add_included_structs(const yaml::Node& node, const ShaderDecl& shader) {
                if (!m_included.insert(shader.name).second) {
                    return;
                }

                for (const std::string& name : shader.includes) {
                    add_included_structs(node, m_loaded.find(name)->second);
                }

                for (const StructDecl& decl : shader.structs) {
                    if (add_name(node, decl.name)) {
                        m_structs.emplace(decl.name, &decl);
                    }
                }
            }

            void parse_structs(const yaml::Node& node) {
                if (!expect(node, yaml::Kind::Map)) {
                    return;
                }

                m_shader.structs.reserve(node.children.size()); // The map below points to the elements.
                for (const yaml::Node& child : node.children) {
                    if (child.key == "Options" || child.key == "Set1" || child.key == "Set2") {
                        fail(child, "the name '" + child.key + "' is reserved");
                    }

                    if (!add_name(child, child.key) || !expect(child, yaml::Kind::Map)) {
                        return;
                    }

                    StructDecl& decl = m_shader.structs.emplace_back();
                    decl.name        = child.key;
                    decl.owner       = m_shader.name;
                    parse_members(child, decl);
                    m_structs.emplace(decl.name, &decl);
                }
            }

            void parse_members(const yaml::Node& node, StructDecl& out_decl) {
                if (node.children.empty()) {
                    fail(node, "struct '" + node.key + "' is empty");
                }

                u64 size = 0;
                for (const yaml::Node& child : node.children) {
                    if (!expect(child, yaml::Kind::Scalar)) {
                        return;
                    }

                    if (!is_identifier(child.key)) {
                        fail(child, "'" + child.key + "' is not a valid name");
                    }

                    StructMember member{.name = child.key, .type = child.value, .array_count = 0, .offset = 0};
                    if (const usize bracket = child.value.find('['); bracket != std::string::npos) {
                        const std::string_view text   = child.value;
                        const std::string_view number = text.substr(bracket + 1, text.size() - bracket - 2);
                        if (!text.ends_with(']') || !parse_number(number, member.array_count)
                            || member.array_count == 0) {
                            fail(child, "expected an array such as float4[8] for '" + child.key + "'");
                        }

                        member.type.resize(bracket);
                    }

                    const u32 element_size = find_size(member.type);
                    if (element_size == 0) {
                        const char* const hint =
                            member.type == "bool" ? ", use uint" : ". Declare structs before their use";
                        fail(child, "unknown type '" + member.type + "'" + hint);
                        return;
                    }

                    member.offset = static_cast<u32>(size);
                    size += u64{element_size} * std::max(member.array_count, 1u);
                    if (size > 65'536) {
                        fail(child, "struct '" + node.key + "' is larger than 64 KiB");
                        return;
                    }

                    out_decl.members.push_back(std::move(member));
                }

                out_decl.size = static_cast<u32>(size);
            }

            /** @brief Return zero for an unknown type. */
            [[nodiscard]] u32 find_size(const std::string& type) const {
                if (const ValueType* const value = find_value_type(type)) {
                    return value->size;
                }

                const auto found = m_structs.find(type);
                return found != m_structs.end() ? found->second->size : 0;
            }

            void parse_constants(const yaml::Node& node) {
                const auto found = m_structs.find(node.value);
                if (found == m_structs.end()) {
                    fail(node, "unknown struct '" + node.value + "'");
                } else if (found->second->size > rhi::MAX_ROOT_CONSTANT_SIZE) {
                    fail(
                        node,
                        "root constants need " + std::to_string(found->second->size) + " bytes, but the limit is "
                            + std::to_string(rhi::MAX_ROOT_CONSTANT_SIZE)
                    );
                } else if (add_name(node, "constants")) {
                    m_shader.constants          = node.value;
                    m_shader.root_constant_size = found->second->size;
                }
            }

            void parse_bindings(const yaml::Node& node) {
                if (!expect(node, yaml::Kind::Map)) {
                    return;
                }

                for (const yaml::Node& set : node.children) {
                    if (set.key != "set1" && set.key != "set2") {
                        fail(set, "expected set1 or set2. The device owns set 0");
                    }

                    if (set.key == "set1" && !m_shader.bindings.empty() && m_shader.bindings.front().is_included) {
                        fail(set, "set1 is already declared by an included file");
                    }

                    if (!expect(set, yaml::Kind::Map)) {
                        return;
                    }

                    if (set.children.empty() || set.children.size() > rhi::MAX_BINDINGS) {
                        fail(set, "expected one to " + std::to_string(rhi::MAX_BINDINGS) + " bindings");
                    }

                    for (usize slot = 0; slot < set.children.size() && m_error.empty(); ++slot) {
                        parse_binding(set.children[slot], set.key == "set1" ? 1 : 2, static_cast<u32>(slot));
                    }
                }

                std::stable_sort(
                    m_shader.bindings.begin(),
                    m_shader.bindings.end(),
                    [](const BindingDecl& lhs, const BindingDecl& rhs) { return lhs.binding.set < rhs.binding.set; }
                );
            }

            void parse_binding(const yaml::Node& node, u32 set, u32 slot) {
                if (!add_name(node, node.key)) {
                    return;
                }

                BindingDecl decl;
                decl.name = node.key;
                decl.type = node.value;
                if (node.kind == yaml::Kind::Map) {
                    for (const yaml::Node& member : node.children) {
                        if (member.key == "type") {
                            decl.type = member.value;
                        } else if (member.key == "format") {
                            decl.format = member.value;
                        } else {
                            fail(member, "unknown member '" + member.key + "' of a binding");
                        }
                    }
                }

                const usize       bracket  = decl.type.find('<');
                const std::string resource = decl.type.substr(0, bracket);
                const auto* const type     = std::find_if(
                    std::begin(RESOURCE_TYPES),
                    std::end(RESOURCE_TYPES),
                    [&](const ResourceType& candidate) { return candidate.name == resource; }
                );
                const bool has_element = bracket != std::string::npos;
                if (type == std::end(RESOURCE_TYPES) || type->has_element != has_element) {
                    fail(node, "unknown resource type '" + decl.type + "'");
                    return;
                }

                if (has_element) {
                    check_element(node, decl.type, bracket, type->takes_structs);
                }

                // DXC would otherwise assume 32 bits per channel, whatever format the texture has.
                const bool needs_format = type->binding == rhi::BindingType::WritableTexture;
                const bool is_known     = std::find(std::begin(TEXEL_FORMATS), std::end(TEXEL_FORMATS), decl.format)
                                          != std::end(TEXEL_FORMATS);
                if (needs_format && !is_known) {
                    fail(
                        node,
                        "writable texture '" + decl.name + "' needs a texel format, such as { type: " + decl.type
                            + ", format: rgba16f }"
                    );
                } else if (!needs_format && !decl.format.empty()) {
                    fail(node, "only writable textures have a format");
                }

                decl.binding = {.set = set, .slot = slot, .type = type->binding};
                m_shader.bindings.push_back(std::move(decl));
            }

            void check_element(const yaml::Node& node, const std::string& type, usize bracket, bool takes_structs) {
                const std::string element   = type.substr(bracket + 1, type.size() - bracket - 2);
                const bool        is_struct = m_structs.contains(element);
                const bool        is_vector = find_value_type(element) != nullptr && !element.ends_with("Index")
                                              && element.find('x') == std::string::npos;
                if (!type.ends_with('>') || !(is_vector || (takes_structs && (is_struct || find_size(element) != 0)))) {
                    fail(node, "unknown element type in '" + type + "'");
                }
            }

            void parse_options(const yaml::Node& node) {
                if (!expect(node, yaml::Kind::Map)) {
                    return;
                }

                std::set<std::string> cpp_names;
                for (const yaml::Node& child : node.children) {
                    if (!add_name(child, child.key)) {
                        return;
                    }

                    const std::string cpp_name = to_lower(child.key);
                    if (!is_identifier(cpp_name) || !cpp_names.insert(cpp_name).second) {
                        fail(child, "option '" + child.key + "' has no valid or new name in C++");
                    }

                    OptionDecl option{.name = child.key, .values = {}};
                    if (child.kind == yaml::Kind::List) {
                        // The name of the C++ enum must not hide a struct.
                        if (const std::string type = to_pascal(child.key); type != child.key) {
                            add_name(child, type);
                        }

                        std::set<std::string> values;
                        for (const yaml::Node& value : child.children) {
                            if (!is_identifier(value.value) || !values.insert(to_pascal(value.value)).second) {
                                fail(value, "'" + value.value + "' is not a valid or new name");
                            }

                            option.values.push_back(value.value);
                        }

                        if (option.values.size() < 2) {
                            fail(child, "option '" + child.key + "' needs at least two values");
                        }
                    } else if (child.value != "bool") {
                        fail(child, "expected bool or a list of values for option '" + child.key + "'");
                    }

                    m_shader.options.push_back(std::move(option));
                }
            }

            void parse_passes(const yaml::Node& node) {
                if (!expect(node, yaml::Kind::Map)) {
                    return;
                }

                std::set<std::string> cpp_names;
                for (const yaml::Node& child : node.children) {
                    if (!is_identifier(child.key) || !cpp_names.insert(to_lower(child.key)).second) {
                        fail(child, "'" + child.key + "' is not a valid or new name");
                    }

                    if (!expect(child, yaml::Kind::Map)) {
                        return;
                    }

                    PassDecl pass;
                    pass.name = child.key;
                    pass.line = child.line;
                    parse_pass(child, pass);
                    m_shader.passes.push_back(std::move(pass));
                }
            }

            void parse_pass(const yaml::Node& node, PassDecl& out_pass) {
                u32               max_variants = DEFAULT_MAX_VARIANTS;
                const yaml::Node* exclusions   = nullptr;
                for (const yaml::Node& member : node.children) {
                    if (member.key == "vertex") {
                        add_stage(member, rhi::ShaderStage::Vertex, out_pass);
                    } else if (member.key == "mesh") {
                        add_stage(member, rhi::ShaderStage::Mesh, out_pass);
                    } else if (member.key == "pixel") {
                        add_stage(member, rhi::ShaderStage::Pixel, out_pass);
                    } else if (member.key == "compute") {
                        add_stage(member, rhi::ShaderStage::Compute, out_pass);
                    } else if (member.key == "options") {
                        parse_pass_options(member, out_pass);
                    } else if (member.key == "exclude") {
                        exclusions = &member;
                    } else if (member.key == "max_variants") {
                        if (!parse_number(member.value, max_variants) || max_variants == 0) {
                            fail(member, "expected a positive number for 'max_variants'");
                        }
                    } else if (member.key == "optimize") {
                        if (member.value != "true" && member.value != "false") {
                            fail(member, "expected true or false for 'optimize'");
                        }

                        out_pass.optimizes = member.value == "true";
                    } else if (member.key == "state") {
                        parse_pass_state(member, {}, out_pass);
                    } else if (member.key == "states") {
                        parse_pass_states(member, out_pass);
                    } else {
                        fail(member, "unknown member '" + member.key + "' of a pass");
                    }
                }

                check_stages(node, out_pass);
                select_variants(node, exclusions, max_variants, out_pass);
            }

            void add_stage(const yaml::Node& node, rhi::ShaderStage stage, PassDecl& out_pass) {
                if (!is_identifier(node.value)) {
                    fail(node, "'" + node.value + "' is not a valid entry point");
                }

                out_pass.stages.push_back({.stage = stage, .entry_point = node.value});
            }

            void check_stages(const yaml::Node& node, PassDecl& out_pass) {
                Flags<rhi::ShaderStage> stages;
                for (const StageDecl& decl : out_pass.stages) {
                    stages |= decl.stage;
                }

                const bool is_compute  = stages == Flags<rhi::ShaderStage>(rhi::ShaderStage::Compute);
                const bool is_graphics = !stages.has(rhi::ShaderStage::Compute)
                                         && stages.has(rhi::ShaderStage::Vertex) != stages.has(rhi::ShaderStage::Mesh);
                if (!is_compute && !is_graphics) {
                    fail(
                        node,
                        "a pass needs a vertex or mesh shader with an optional pixel shader, or one compute shader"
                    );
                } else if (is_compute && !out_pass.states.empty()) {
                    fail(node, "a compute pass has no render state");
                } else if (is_graphics && out_pass.states.empty()) {
                    out_pass.states.emplace_back();
                }
            }

            void parse_pass_state(const yaml::Node& node, const std::string& name, PassDecl& out_pass) {
                if (name.empty() && !out_pass.states.empty()) {
                    fail(node, "a pass has either 'state' or 'states'");
                }

                StateDecl state;
                state.name = name;
                if (const std::string error = parse_state(m_file, node, state); !error.empty() && m_error.empty()) {
                    m_error = error;
                }

                out_pass.states.push_back(std::move(state));
            }

            void parse_pass_states(const yaml::Node& node, PassDecl& out_pass) {
                if (!expect(node, yaml::Kind::Map)) {
                    return;
                }

                if (!out_pass.states.empty() || node.children.empty()) {
                    fail(node, "a pass has either 'state' or at least one named state in 'states'");
                }

                for (const yaml::Node& child : node.children) {
                    if (!is_identifier(child.key)) {
                        fail(child, "'" + child.key + "' is not a valid name");
                    }

                    parse_pass_state(child, child.key, out_pass);
                }
            }

            [[nodiscard]] usize find_option(const std::string& name) const {
                usize index = 0;
                while (index < m_shader.options.size() && m_shader.options[index].name != name) {
                    ++index;
                }

                return index;
            }

            void parse_pass_options(const yaml::Node& node, PassDecl& out_pass) {
                if (!expect(node, yaml::Kind::List)) {
                    return;
                }

                for (const yaml::Node& child : node.children) {
                    const usize option = find_option(child.value);
                    if (option == m_shader.options.size()) {
                        fail(child, "unknown option '" + child.value + "'");
                    } else if (std::find(out_pass.options.begin(), out_pass.options.end(), option)
                               != out_pass.options.end()) {
                        fail(child, "option '" + child.value + "' is listed twice");
                    }

                    out_pass.options.push_back(option);
                }
            }

            void select_variants(
                const yaml::Node& node,
                const yaml::Node* exclusions,
                u32               max_variants,
                PassDecl&         out_pass
            ) {
                if (!m_error.empty()) {
                    return;
                }

                u64 count = 1;
                for (const usize option : out_pass.options) {
                    count *= m_shader.options[option].get_count();
                    if (count > MAX_OPTION_COMBINATIONS) {
                        fail(node, "pass '" + node.key + "' has too many options");
                        return;
                    }
                }

                out_pass.variants.assign(static_cast<usize>(count), true);
                if (exclusions != nullptr) {
                    exclude_variants(*exclusions, out_pass);
                }

                const auto used = std::count(out_pass.variants.begin(), out_pass.variants.end(), true);
                if (used == 0) {
                    fail(node, "all variants of pass '" + node.key + "' are excluded");
                } else if (used > max_variants) {
                    fail(
                        node,
                        "pass '" + node.key + "' has " + std::to_string(used) + " variants, but the limit is "
                            + std::to_string(max_variants) + ". Exclude some or raise 'max_variants'"
                    );
                }
            }

            /** @brief Each map names option values. Variants that match all of them are not compiled. */
            void exclude_variants(const yaml::Node& node, PassDecl& out_pass) {
                if (!expect(node, yaml::Kind::List)) {
                    return;
                }

                for (const yaml::Node& rule : node.children) {
                    if (!expect(rule, yaml::Kind::Map)) {
                        return;
                    }

                    std::vector<std::pair<usize, u32>> values;
                    for (const yaml::Node& member : rule.children) {
                        const usize option = find_option(member.key);
                        if (std::find(out_pass.options.begin(), out_pass.options.end(), option)
                            == out_pass.options.end()) {
                            fail(member, "the pass does not use option '" + member.key + "'");
                            return;
                        }

                        static const std::vector<std::string> s_bool_values = {"false", "true"};

                        const auto& names =
                            m_shader.options[option].values.empty() ? s_bool_values : m_shader.options[option].values;
                        const auto value = std::find(names.begin(), names.end(), member.value);
                        if (value == names.end()) {
                            fail(member, "option '" + member.key + "' has no value '" + member.value + "'");
                            return;
                        }

                        values.emplace_back(option, static_cast<u32>(value - names.begin()));
                    }

                    if (values.empty()) {
                        fail(rule, "an exclusion needs at least one option");
                    }

                    for (u32 variant = 0; variant < out_pass.variants.size(); ++variant) {
                        const bool matches = std::all_of(values.begin(), values.end(), [&](const auto& value) {
                            return get_option_value(m_shader, out_pass, value.first, variant) == value.second;
                        });
                        if (matches) {
                            out_pass.variants[variant] = false;
                        }
                    }
                }
            }

            /** @brief Hash everything that generated C++ code relies on. Render states are not part of it. */
            [[nodiscard]] u64 compute_interface_hash() const {
                std::string text = m_shader.name + "\n";
                for (const auto& [name, decl] : m_structs) {
                    text += "struct " + name + "\n";
                    for (const StructMember& member : decl->members) {
                        text += member.type + " " + member.name + " " + std::to_string(member.array_count) + "\n";
                    }
                }

                text += "constants " + m_shader.constants + "\n";
                for (const BindingDecl& binding : m_shader.bindings) {
                    text += "binding " + std::to_string(binding.binding.set) + " " + binding.type + " " + binding.format
                            + " " + binding.name + "\n";
                }

                for (const PassDecl& pass : m_shader.passes) {
                    text += "pass " + pass.name + "\n";
                    for (const usize index : pass.options) {
                        text += "option " + m_shader.options[index].name;
                        for (const std::string& value : m_shader.options[index].values) {
                            text += " " + value;
                        }

                        text += "\n";
                    }
                }

                return compute_checksum(std::as_bytes(Span<const char>(text)));
            }

        private:
            const ShaderSet&                         m_loaded;
            ShaderDecl&                              m_shader;
            std::string                              m_file;
            std::string                              m_error;
            std::set<std::string>                    m_names;
            std::set<std::string>                    m_included;
            std::map<std::string, const StructDecl*> m_structs; ///< Own and included ones.
        };

        /** @brief Loads files after the ones that they include. */
        class Loader {
        public:
            Loader(const std::vector<std::filesystem::path>& inputs, ShaderSet& shaders)
                : m_shaders(shaders) {
                for (const std::filesystem::path& input : inputs) {
                    m_inputs.insert(to_utf8(input));
                }
            }

            [[nodiscard]] std::string load_all() {
                for (const std::string& input : m_inputs) {
                    if (std::string error = load(input); !error.empty()) {
                        return error;
                    }
                }

                return {};
            }

        private:
            [[nodiscard]] std::string load(const std::string& file) {
                if (m_finished.contains(file)) {
                    return {};
                }

                if (!m_active.insert(file).second) {
                    return make_error(file, 1, "the file includes itself");
                }

                std::string text;
                if (!read_file(from_utf8(file), text)) {
                    return file + ": error: cannot open the declaration";
                }

                yaml::Node root;
                if (const yaml::Error error = yaml::parse(file, text, root); !error.message.empty()) {
                    return make_error(file, error.line, error.message);
                }

                if (std::string error = load_includes(file, root); !error.empty()) {
                    return error;
                }

                ShaderDecl shader;
                shader.path                  = from_utf8(file);
                const yaml::Node* const name = root.find("shader");
                if (name == nullptr || !is_identifier(name->value) || shader.path.stem() != name->value) {
                    return make_error(file, name != nullptr ? name->line : 1, "'shader' must be the name of the file");
                }

                shader.name = name->value;
                if (std::string error = Parser(m_shaders, shader).parse(root); !error.empty()) {
                    return error;
                }

                if (!m_shaders.emplace(shader.name, std::move(shader)).second) {
                    return make_error(file, name->line, "another shader has the same name");
                }

                m_finished.insert(file);
                return {};
            }

            [[nodiscard]] std::string load_includes(const std::string& file, const yaml::Node& root) {
                const yaml::Node* const includes = root.find("include");
                if (includes == nullptr) {
                    return {};
                }

                for (const yaml::Node& child : includes->children) {
                    const std::string path = to_utf8(from_utf8(file).parent_path() / from_utf8(child.value));
                    if (!m_inputs.contains(path)) {
                        return make_error(file, child.line, "add the included file to the inputs: " + child.value);
                    }

                    if (std::string error = load(path); !error.empty()) {
                        return error;
                    }
                }

                return {};
            }

        private:
            ShaderSet&            m_shaders;
            std::set<std::string> m_inputs;
            std::set<std::string> m_active;
            std::set<std::string> m_finished;
        };

    } // namespace

    const ValueType* find_value_type(std::string_view name) {
        const auto* const found =
            std::find_if(std::begin(VALUE_TYPES), std::end(VALUE_TYPES), [&](const ValueType& type) {
                return type.name == name;
            });
        return found != std::end(VALUE_TYPES) ? found : nullptr;
    }

    u32 get_option_value(const ShaderDecl& shader, const PassDecl& pass, usize option, u32 variant) {
        for (const usize index : pass.options) {
            const u32 count = shader.options[index].get_count();
            if (index == option) {
                return variant % count;
            }

            variant /= count;
        }

        return 0;
    }

    std::string load_declarations(const std::vector<std::filesystem::path>& inputs, ShaderSet& out_shaders) {
        return Loader(inputs, out_shaders).load_all();
    }

    std::string make_error(const std::string& file, u32 line, const std::string& message) {
        return file + ":" + std::to_string(line) + ": error: " + message;
    }

} // namespace wmoge::shader_tools
