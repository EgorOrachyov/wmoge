// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/material_tools/shader_graph.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace wmoge::material_tools {

    namespace {

        using render::ShaderGraphInputSource;
        using render::ShaderGraphNodeSource;
        using render::ShaderGraphSource;
        using serialization_tools::Diagnostics;

        constexpr u32 MAX_CHANNELS = 4;

        /** @brief Node that joins single numbers to a vector. Its size is the number of its inputs. */
        constexpr StringView COMBINE = "combine";

        /** @brief Nodes without resources, which every domain offers. */
        [[nodiscard]] const std::vector<GraphNodeType>& get_math_nodes() {
            static const std::vector<GraphNodeType> s_nodes = {
                {.name = "constant", .code = "$0", .inputs = {{"value"}}},
                {.name = COMBINE, .inputs = {{"x", 1}, {"y", 1}, {"z", 1, "0.0"}, {"w", 1, "0.0"}}},
                {.name = "add", .code = "$0 + $1", .inputs = {{"a"}, {"b"}}},
                {.name = "subtract", .code = "$0 - $1", .inputs = {{"a"}, {"b"}}},
                {.name = "multiply", .code = "$0 * $1", .inputs = {{"a"}, {"b"}}},
                {.name = "divide", .code = "$0 / $1", .inputs = {{"a"}, {"b"}}},
                {.name = "min", .code = "min($0, $1)", .inputs = {{"a"}, {"b"}}},
                {.name = "max", .code = "max($0, $1)", .inputs = {{"a"}, {"b"}}},
                {.name = "power", .code = "pow(max($0, 0.0), $1)", .inputs = {{"a"}, {"b"}}},
                {.name = "step", .code = "step($0, $1)", .inputs = {{"edge"}, {"a"}}},
                {.name = "abs", .code = "abs($0)", .inputs = {{"a"}}},
                {.name = "floor", .code = "floor($0)", .inputs = {{"a"}}},
                {.name = "ceil", .code = "ceil($0)", .inputs = {{"a"}}},
                {.name = "fraction", .code = "frac($0)", .inputs = {{"a"}}},
                {.name = "square_root", .code = "sqrt(max($0, 0.0))", .inputs = {{"a"}}},
                {.name = "sine", .code = "sin($0)", .inputs = {{"a"}}},
                {.name = "cosine", .code = "cos($0)", .inputs = {{"a"}}},
                {.name = "saturate", .code = "saturate($0)", .inputs = {{"a"}}},
                {.name = "one_minus", .code = "1.0 - $0", .inputs = {{"a"}}},
                {.name = "negate", .code = "-$0", .inputs = {{"a"}}},
                {.name = "lerp", .code = "lerp($0, $1, $2)", .inputs = {{"a"}, {"b"}, {"t"}}},
                {.name = "clamp", .code = "clamp($0, $1, $2)", .inputs = {{"a"}, {"min"}, {"max"}}},
                {.name = "smooth_step", .code = "smoothstep($0, $1, $2)", .inputs = {{"min"}, {"max"}, {"a"}}},
                {.name = "dot", .code = "dot($0, $1)", .size = 1, .inputs = {{"a"}, {"b"}}},
                {.name = "length", .code = "length($0)", .size = 1, .inputs = {{"a"}}},
                {.name = "distance", .code = "distance($0, $1)", .size = 1, .inputs = {{"a"}, {"b"}}},
                {.name = "normalize", .code = "$0 * rsqrt(max(dot($0, $0), 1e-20))", .inputs = {{"a"}}},
                {.name = "cross", .code = "cross($0, $1)", .size = 3, .inputs = {{"a", 3}, {"b", 3}}},
            };
            return s_nodes;
        }

        [[nodiscard]] bool is_name(StringView text) {
            const auto is_letter = [](char symbol) {
                return (symbol >= 'a' && symbol <= 'z') || (symbol >= 'A' && symbol <= 'Z') || symbol == '_';
            };
            return !text.empty() && is_letter(text[0]) && std::ranges::all_of(text, [&](char symbol) {
                return is_letter(symbol) || (symbol >= '0' && symbol <= '9');
            });
        }

        [[nodiscard]] std::string get_type(u32 size) {
            return size == 1 ? "float" : "float" + std::to_string(size);
        }

        /** @brief Return the shortest text that restores the same number. */
        [[nodiscard]] std::string to_text(f32 value) {
            char text[32];
            std::snprintf(text, sizeof(text), "%.9g", static_cast<double>(value));
            std::string result = text;
            return result.find_first_of(".e") == std::string::npos ? result + ".0" : result;
        }

        /** @brief HLSL that reads a value and its number of channels. Zero marks an invalid value. */
        struct Operand {
            std::string code;
            u32         size = 0;
        };

        /** @brief One calculation whose inputs were calculated by earlier operations. */
        struct Operation {
            const GraphNodeType* type = nullptr;
            StringView           node;
            u32                  size      = 0;
            u32                  slot      = 0;
            u32                  slot_size = 0;
            std::vector<Operand> inputs;
        };

        /** @brief Return how often a node reads textures. */
        [[nodiscard]] u32 count_samples(const GraphNodeType& type) {
            const bool has_texture = type.slot == GraphSlotKind::Texture || type.slot == GraphSlotKind::NormalMap;
            return type.sample_count + (has_texture ? 1 : 0);
        }

        /** @brief Checks a graph and orders its operations. */
        class Lowering {
        public:
            Lowering(
                const ShaderGraphSource& graph,
                const GraphSlots&        slots,
                const GraphDomain&       domain,
                Diagnostics&             diagnostics
            )
                : m_graph(graph),
                  m_slots(slots),
                  m_domain(domain),
                  m_diagnostics(diagnostics),
                  m_states(graph.nodes.size()) {}

            [[nodiscard]] bool run(std::vector<Operation>& out_operations, std::vector<Operand>& out_outputs) {
                const usize problem_count = m_diagnostics.items.size();
                if (m_graph.nodes.size() > m_domain.max_nodes) {
                    m_diagnostics.add(
                        0,
                        "graph.nodes",
                        "a graph can have at most " + std::to_string(m_domain.max_nodes) + " nodes"
                    );
                    return false;
                }

                find_nodes();
                find_outputs(out_outputs);
                const usize used_count = m_operations.size();

                // Unused nodes create no code, but their mistakes would appear later otherwise.
                for (usize i = 0; i < m_graph.nodes.size(); ++i) {
                    static_cast<void>(visit(i));
                }

                m_operations.erase(m_operations.begin() + static_cast<isize>(used_count), m_operations.end());
                check_samples();
                out_operations = std::move(m_operations);
                return m_diagnostics.items.size() == problem_count;
            }

        private:
            enum class State : u8 {
                New,
                Active,
                Done,
            };

            struct NodeState {
                State state = State::New;
                u32   index = 0; ///< Of the operation.
                u32   size  = 0; ///< Zero after a mistake.
            };

            void report(usize node, const std::string& message) {
                const ShaderGraphNodeSource& source = m_graph.nodes[node];
                const std::string            name   = source.name.empty() ? "" : " '" + source.name + "'";
                m_diagnostics.add(0, "graph.nodes[" + std::to_string(node) + "]", "node" + name + ": " + message);
            }

            [[nodiscard]] const GraphNodeType* find_type(StringView name) const {
                for (const std::vector<GraphNodeType>* const nodes : {&get_math_nodes(), &m_domain.nodes}) {
                    const auto type = std::ranges::find(*nodes, name, &GraphNodeType::name);
                    if (type != nodes->end()) {
                        return &*type;
                    }
                }

                return nullptr;
            }

            void find_nodes() {
                for (usize i = 0; i < m_graph.nodes.size(); ++i) {
                    const std::string& name = m_graph.nodes[i].name;
                    if (!is_name(name)) {
                        report(i, "a name consists of letters, digits and underscores");
                    } else if (!m_nodes.emplace(name, i).second) {
                        report(i, "another node has the same name");
                    }
                }
            }

            void find_outputs(std::vector<Operand>& out_outputs) {
                out_outputs.resize(m_domain.outputs.size());
                for (const ShaderGraphInputSource& source : m_graph.outputs) {
                    const auto fail = [&](const std::string& message) {
                        m_diagnostics.add(0, "graph.outputs", "output '" + source.name + "': " + message);
                    };
                    const auto output = std::ranges::find(m_domain.outputs, source.name, &GraphOutput::name);
                    if (output == m_domain.outputs.end()) {
                        fail("no such output exists");
                        continue;
                    }

                    Operand& operand = out_outputs[static_cast<usize>(output - m_domain.outputs.begin())];
                    if (!operand.code.empty()) {
                        fail("it is set twice");
                        continue;
                    }

                    operand = get_operand(source, fail);
                    if (operand.size != 0 && operand.size != 1 && operand.size != output->size) {
                        fail(describe_size(output->size, operand.size));
                    }

                    operand = widen(std::move(operand), output->size);
                }
            }

            /** @brief Order a node after its inputs. Return null after a mistake. */
            [[nodiscard]] const NodeState* visit(usize index) {
                NodeState& state = m_states[index];
                if (state.state == State::Active) {
                    report(index, "it depends on its own result");
                    return nullptr;
                }

                if (state.state == State::New) {
                    state.state = State::Active;
                    Operation operation;
                    if (make_operation(index, operation)) {
                        state.size  = operation.size;
                        state.index = static_cast<u32>(m_operations.size());
                        m_operations.push_back(std::move(operation));
                    }

                    state.state = State::Done;
                }

                return state.size != 0 ? &state : nullptr;
            }

            [[nodiscard]] bool make_operation(usize index, Operation& out_operation) {
                const ShaderGraphNodeSource& node = m_graph.nodes[index];
                const GraphNodeType* const   type = find_type(node.type);
                if (type == nullptr) {
                    report(index, "the type '" + node.type + "' does not exist here");
                    return false;
                }

                out_operation.type    = type;
                out_operation.node    = node.name;
                const bool has_slot   = find_slot(index, out_operation);
                const bool has_inputs = find_inputs(index, out_operation);
                return has_slot && has_inputs;
            }

            [[nodiscard]] bool find_slot(usize index, Operation& out_operation) {
                const ShaderGraphNodeSource& node = m_graph.nodes[index];
                const GraphSlotKind          kind = out_operation.type->slot;
                if (kind == GraphSlotKind::None) {
                    if (!node.slot.empty()) {
                        report(index, "this type has no slot");
                    }

                    return node.slot.empty();
                }

                if (kind == GraphSlotKind::Parameter) {
                    for (const GraphParameter& parameter : m_slots.parameters) {
                        if (parameter.name == node.slot) {
                            out_operation.slot_size = parameter.size;
                            return true;
                        }

                        out_operation.slot += parameter.size;
                    }

                    report(index, "the parameter '" + node.slot + "' does not exist");
                    return false;
                }

                const auto texture = std::ranges::find(m_slots.textures, node.slot, &GraphTexture::name);
                if (texture == m_slots.textures.end()) {
                    report(index, "the texture slot '" + node.slot + "' does not exist");
                    return false;
                }

                if ((texture->use == render::TextureUse::Normal) != (kind == GraphSlotKind::NormalMap)) {
                    report(
                        index,
                        kind == GraphSlotKind::NormalMap ? "the texture slot needs the use 'Normal'"
                                                         : "use the type 'normal_map' for normal maps"
                    );
                    return false;
                }

                out_operation.slot = static_cast<u32>(texture - m_slots.textures.begin());
                return true;
            }

            [[nodiscard]] bool find_inputs(usize index, Operation& out_operation) {
                const ShaderGraphNodeSource& node     = m_graph.nodes[index];
                const GraphNodeType&         type     = *out_operation.type;
                std::vector<Operand>&        operands = out_operation.inputs;
                operands.resize(type.inputs.size());
                bool is_valid  = true;
                u32  max_size  = 1;
                u32  set_count = 0;
                for (const ShaderGraphInputSource& source : node.inputs) {
                    const auto fail = [&](const std::string& message) {
                        report(index, "input '" + source.name + "': " + message);
                        is_valid = false;
                    };
                    const auto input = std::ranges::find(type.inputs, source.name, &GraphNodeInput::name);
                    if (input == type.inputs.end()) {
                        fail("no such input exists");
                        continue;
                    }

                    Operand& operand = operands[static_cast<usize>(input - type.inputs.begin())];
                    if (!operand.code.empty()) {
                        fail("it is set twice");
                        continue;
                    }

                    operand = get_operand(source, fail);
                    if (input->size != 0 && operand.size > 1 && operand.size != input->size) {
                        fail(describe_size(input->size, operand.size));
                    }

                    is_valid = is_valid && operand.size != 0;
                    max_size = std::max(max_size, operand.size);
                    ++set_count;
                }

                for (usize i = 0; i < type.inputs.size(); ++i) {
                    const GraphNodeInput& input = type.inputs[i];
                    if (operands[i].code.empty() && is_valid) {
                        if (input.initial.empty()) {
                            report(index, "input '" + std::string(input.name) + "' has no value");
                            is_valid = false;
                        }

                        operands[i] = {.code = std::string(input.initial), .size = std::max(input.size, 1u)};
                    }
                }

                if (!is_valid) {
                    return false;
                }

                if (type.name == COMBINE) {
                    if (has_input(node, "w") && !has_input(node, "z")) {
                        report(index, "input 'w' needs a value for 'z'");
                        return false;
                    }

                    operands.resize(set_count);
                    out_operation.size = set_count;
                    return true;
                }

                for (usize i = 0; i < operands.size(); ++i) {
                    const u32 size = type.inputs[i].size != 0 ? type.inputs[i].size : max_size;
                    if (operands[i].size != 1 && operands[i].size != size) {
                        report(
                            index,
                            "the inputs have " + std::to_string(operands[i].size) + " and " + std::to_string(size)
                                + " channels"
                        );
                        return false;
                    }

                    operands[i] = widen(std::move(operands[i]), size);
                }

                out_operation.size = type.size != 0 ? type.size : max_size;
                if (type.slot == GraphSlotKind::Parameter) {
                    out_operation.size = out_operation.slot_size;
                }

                return true;
            }

            [[nodiscard]] static bool has_input(const ShaderGraphNodeSource& node, StringView name) {
                return std::ranges::any_of(node.inputs, [&](const auto& input) { return input.name == name; });
            }

            [[nodiscard]] static std::string describe_size(u32 wanted, u32 found) {
                return "it needs " + std::to_string(wanted) + " channels but gets " + std::to_string(found);
            }

            /** @brief Repeat a single number in all channels. */
            [[nodiscard]] static Operand widen(Operand operand, u32 size) {
                if (operand.size == 1 && size > 1) {
                    operand.code = "(" + get_type(size) + ")" + operand.code;
                }

                operand.size = size;
                return operand;
            }

            /** @brief Return the code for a value. Calls `fail` with the message of a mistake. */
            template<typename F>
            [[nodiscard]] Operand get_operand(const ShaderGraphInputSource& input, const F& fail) {
                const Operand invalid{.code = "?"};
                if (input.source.empty() == input.value.empty()) {
                    fail("it needs either a source or a value");
                    return invalid;
                }

                if (!input.value.empty()) {
                    const u32 size = static_cast<u32>(input.value.size());
                    if (size > MAX_CHANNELS
                        || !std::ranges::all_of(input.value, [](f32 x) { return std::isfinite(x); })) {
                        fail("a value has one to four finite numbers");
                        return invalid;
                    }

                    std::string code = size == 1 ? "(" : get_type(size) + "(";
                    for (u32 i = 0; i < size; ++i) {
                        code += (i != 0 ? ", " : "") + to_text(input.value[i]);
                    }

                    return {.code = code + ")", .size = size};
                }

                const usize      dot  = input.source.find('.');
                const StringView name = StringView(input.source).substr(0, dot);
                const auto       node = m_nodes.find(name);
                if (node == m_nodes.end()) {
                    fail("the node '" + std::string(name) + "' does not exist");
                    return invalid;
                }

                const NodeState* const state = visit(node->second);
                if (state == nullptr) {
                    return invalid; // Already reported.
                }

                Operand result{.code = "v" + std::to_string(state->index), .size = state->size};
                if (dot != std::string::npos) {
                    const StringView channels = StringView(input.source).substr(dot + 1);
                    if (!are_channels(channels, state->size)) {
                        fail(
                            "the channels '" + std::string(channels) + "' do not fit a value with "
                            + std::to_string(state->size)
                        );
                        return invalid;
                    }

                    result.code += "." + std::string(channels);
                    result.size = static_cast<u32>(channels.size());
                }

                return result;
            }

            [[nodiscard]] static bool are_channels(StringView text, u32 size) {
                for (const StringView names : {StringView("xyzw"), StringView("rgba")}) {
                    const StringView known = names.substr(0, size);
                    if (!text.empty() && text.size() <= MAX_CHANNELS
                        && text.find_first_not_of(known) == StringView::npos) {
                        return true;
                    }
                }

                return false;
            }

            void check_samples() {
                u32 count = 0;
                for (const Operation& operation : m_operations) {
                    count += count_samples(*operation.type);
                }

                if (count > m_domain.max_texture_samples) {
                    m_diagnostics.add(
                        0,
                        "graph.nodes",
                        "a graph can read textures at most " + std::to_string(m_domain.max_texture_samples) + " times"
                    );
                }
            }

        private:
            const ShaderGraphSource&                  m_graph;
            const GraphSlots&                         m_slots;
            const GraphDomain&                        m_domain;
            Diagnostics&                              m_diagnostics;
            std::vector<NodeState>                    m_states;
            std::map<std::string, usize, std::less<>> m_nodes;
            std::vector<Operation>                    m_operations;
        };

        /** @brief Fill the placeholders of a code pattern. */
        [[nodiscard]] std::string expand(StringView pattern, const Operation& operation) {
            std::string result;
            for (usize i = 0; i < pattern.size(); ++i) {
                if (pattern[i] != '$') {
                    result += pattern[i];
                    continue;
                }

                const char key = pattern[++i];
                if (key == 's') {
                    result += std::to_string(operation.slot);
                } else if (key == 'n') {
                    result += operation.size == 1 ? "" : std::to_string(operation.size);
                } else {
                    result += operation.inputs[static_cast<usize>(key - '0')].code;
                }
            }

            return result;
        }

        [[nodiscard]] std::string emit(const Operation& operation) {
            if (operation.type->name != COMBINE) {
                return expand(operation.type->code, operation);
            }

            std::string result = get_type(operation.size) + "(";
            for (usize i = 0; i < operation.inputs.size(); ++i) {
                result += (i != 0 ? ", " : "") + operation.inputs[i].code;
            }

            return result + ")";
        }

    } // namespace

    GraphSlots get_slots(
        Span<const render::MaterialParameterSource>   parameters,
        Span<const render::MaterialTextureSlotSource> textures
    ) {
        GraphSlots slots;
        for (const render::MaterialParameterSource& parameter : parameters) {
            slots.parameters.push_back({.name = parameter.name, .size = static_cast<u32>(parameter.value.size())});
        }

        for (const render::MaterialTextureSlotSource& texture : textures) {
            slots.textures.push_back({.name = texture.name, .use = texture.use});
        }

        return slots;
    }

    bool check_slots(const GraphSlots& slots, const GraphDomain& domain, Diagnostics& diagnostics) {
        const usize          problem_count = diagnostics.items.size();
        std::set<StringView> names;
        const auto           check_name = [&](const std::string& path, StringView name) {
            if (!is_name(name)) {
                diagnostics.add(0, path, "a name consists of letters, digits and underscores");
            } else if (!names.insert(name).second) {
                diagnostics.add(0, path, "the name '" + std::string(name) + "' is used twice");
            }
        };

        u32 value_count = 0;
        for (usize i = 0; i < slots.parameters.size(); ++i) {
            const GraphParameter& parameter = slots.parameters[i];
            const std::string     path      = "parameters[" + std::to_string(i) + "]";
            check_name(path, parameter.name);
            if (parameter.size == 0 || parameter.size > MAX_CHANNELS) {
                diagnostics.add(0, path, "a parameter has one to four numbers");
            }

            value_count += parameter.size;
        }

        names.clear();
        for (usize i = 0; i < slots.textures.size(); ++i) {
            check_name("textures[" + std::to_string(i) + "]", slots.textures[i].name);
        }

        if (value_count > domain.max_parameter_values) {
            diagnostics.add(
                0,
                "parameters",
                "all parameters together can have at most " + std::to_string(domain.max_parameter_values)
                    + " numbers, not " + std::to_string(value_count)
            );
        }

        if (slots.textures.size() > domain.max_textures) {
            diagnostics
                .add(0, "textures", "there can be at most " + std::to_string(domain.max_textures) + " texture slots");
        }

        return diagnostics.items.size() == problem_count;
    }

    bool compile_graph(
        const ShaderGraphSource& graph,
        const GraphSlots&        slots,
        const GraphDomain&       domain,
        Diagnostics&             diagnostics,
        GraphCode&               out_code
    ) {
        std::vector<Operation> operations;
        std::vector<Operand>   outputs;
        if (!Lowering(graph, slots, domain, diagnostics).run(operations, outputs)) {
            return false;
        }

        out_code = {.operation_count = static_cast<u32>(operations.size())};
        for (usize i = 0; i < operations.size(); ++i) {
            const Operation& operation = operations[i];
            out_code.statements += "const " + get_type(operation.size) + " v" + std::to_string(i) + " = "
                                   + emit(operation) + "; // " + std::string(operation.node) + "\n";
            out_code.sample_count += count_samples(*operation.type);
        }

        for (usize i = 0; i < outputs.size(); ++i) {
            if (!outputs[i].code.empty()) {
                const Operation output{.inputs = {outputs[i]}};
                out_code.statements += expand(domain.outputs[i].code, output) + "\n";
            }
        }

        return true;
    }

} // namespace wmoge::material_tools
