// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "declaration_internal.hpp"

#include <wmoge/core/span.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace wmoge::shader_tools {

    namespace {

        // The names follow the order of the enumerators.
        constexpr std::string_view TOPOLOGIES[] =
            {"triangle_list", "triangle_strip", "line_list", "line_strip", "point_list"};
        constexpr std::string_view FILL_MODES[]    = {"solid", "wireframe"};
        constexpr std::string_view CULL_MODES[]    = {"none", "front", "back"};
        constexpr std::string_view BLEND_OPS[]     = {"add", "subtract", "reverse_subtract", "min", "max"};
        constexpr std::string_view BLEND_FACTORS[] = {
            "zero",
            "one",
            "source_color",
            "one_minus_source_color",
            "source_alpha",
            "one_minus_source_alpha",
            "destination_color",
            "one_minus_destination_color",
            "destination_alpha",
            "one_minus_destination_alpha",
        };
        constexpr std::string_view COMPARE_OPS[] =
            {"never", "less", "equal", "less_or_equal", "greater", "not_equal", "greater_or_equal", "always"};
        constexpr std::string_view STENCIL_OPS[] = {
            "keep",
            "zero",
            "replace",
            "increment_and_clamp",
            "decrement_and_clamp",
            "invert",
            "increment_and_wrap",
            "decrement_and_wrap",
        };

        /** @brief Reads the members of a state and keeps the first error. */
        class StateParser {
        public:
            explicit StateParser(const std::string& file)
                : m_file(file) {}

            [[nodiscard]] const std::string& get_error() const { return m_error; }

            void parse(const yaml::Node& node, StateDecl& out_state) {
                if (!expect_map(node)) {
                    return;
                }

                for (const yaml::Node& member : node.children) {
                    if (member.key == "topology") {
                        read_enum(member, TOPOLOGIES, out_state.topology);
                    } else if (member.key == "fill") {
                        read_enum(member, FILL_MODES, out_state.fill_mode);
                    } else if (member.key == "cull") {
                        read_enum(member, CULL_MODES, out_state.cull_mode);
                    } else if (member.key == "depth") {
                        parse_depth(member, out_state.depth_stencil);
                    } else if (member.key == "depth_bias") {
                        parse_depth_bias(member, out_state.depth_bias);
                    } else if (member.key == "stencil") {
                        parse_stencil(member, out_state.depth_stencil);
                    } else if (member.key == "blend") {
                        parse_blend(member, out_state.targets);
                    } else {
                        fail_unknown(member);
                    }
                }
            }

        private:
            void fail(const yaml::Node& node, const std::string& message) {
                if (m_error.empty()) {
                    m_error = make_error(m_file, node.line, message);
                }
            }

            void fail_unknown(const yaml::Node& node) { fail(node, "unknown state '" + node.key + "'"); }

            bool expect_map(const yaml::Node& node) {
                if (node.kind != yaml::Kind::Map) {
                    fail(node, "expected a map for '" + node.key + "'");
                    return false;
                }

                return true;
            }

            template<typename E, usize N>
            void read_enum(const yaml::Node& node, const std::string_view (&names)[N], E& out_value) {
                const auto found = std::find(std::begin(names), std::end(names), node.value);
                if (node.kind == yaml::Kind::Scalar && found != std::end(names)) {
                    out_value = static_cast<E>(found - std::begin(names));
                    return;
                }

                std::string expected;
                for (const std::string_view name : names) {
                    expected += expected.empty() ? "" : ", ";
                    expected += name;
                }

                fail(node, "unknown value '" + node.value + "' of '" + node.key + "', expected one of: " + expected);
            }

            void read_bool(const yaml::Node& node, bool& out_value) {
                if (node.value != "true" && node.value != "false") {
                    fail(node, "expected true or false for '" + node.key + "'");
                }

                out_value = node.value == "true";
            }

            void read_number(const yaml::Node& node, f32& out_value) {
                char*       end    = nullptr;
                const float number = std::strtof(node.value.c_str(), &end);
                if (node.value.empty() || *end != '\0' || !std::isfinite(number)) {
                    fail(node, "expected a number for '" + node.key + "'");
                }

                out_value = number;
            }

            /** @brief Accept decimal and 0x hexadecimal numbers from 0 to 255. */
            void read_byte(const yaml::Node& node, u8& out_value) {
                const bool        is_hex = node.value.starts_with("0x");
                const char* const first  = node.value.data() + (is_hex ? 2 : 0);
                const char* const last   = node.value.data() + node.value.size();
                const auto        result = std::from_chars(first, last, out_value, is_hex ? 16 : 10);
                if (result.ec != std::errc{} || result.ptr != last) {
                    fail(node, "expected a number from 0 to 255 for '" + node.key + "'");
                }
            }

            /** @brief Reversed depth: nearer surfaces are greater. */
            void parse_depth(const yaml::Node& node, rhi::DepthStencilState& out_state) {
                if (node.kind == yaml::Kind::Scalar) {
                    if (node.value != "disabled" && node.value != "read" && node.value != "write") {
                        fail(node, "expected disabled, read, write or a map for 'depth'");
                    }

                    out_state.tests_depth  = node.value != "disabled";
                    out_state.writes_depth = node.value == "write";
                    return;
                }

                if (!expect_map(node)) {
                    return;
                }

                out_state.tests_depth = true;
                for (const yaml::Node& member : node.children) {
                    if (member.key == "write") {
                        read_bool(member, out_state.writes_depth);
                    } else if (member.key == "compare") {
                        read_enum(member, COMPARE_OPS, out_state.depth_compare);
                    } else {
                        fail_unknown(member);
                    }
                }
            }

            void parse_depth_bias(const yaml::Node& node, rhi::DepthBias& out_bias) {
                if (!expect_map(node)) {
                    return;
                }

                for (const yaml::Node& member : node.children) {
                    if (member.key == "constant") {
                        read_number(member, out_bias.constant);
                    } else if (member.key == "slope") {
                        read_number(member, out_bias.slope);
                    } else if (member.key == "clamp") {
                        read_number(member, out_bias.clamp);
                    } else {
                        fail_unknown(member);
                    }
                }
            }

            void parse_stencil(const yaml::Node& node, rhi::DepthStencilState& out_state) {
                if (!expect_map(node)) {
                    return;
                }

                out_state.tests_stencil = true;
                for (const yaml::Node& member : node.children) {
                    if (member.key == "read_mask") {
                        read_byte(member, out_state.stencil_read_mask);
                    } else if (member.key == "write_mask") {
                        read_byte(member, out_state.stencil_write_mask);
                    } else if (member.key == "reference") {
                        read_byte(member, out_state.stencil_reference);
                    } else if (member.key == "front") {
                        parse_stencil_face(member, out_state.front);
                    } else if (member.key == "back") {
                        parse_stencil_face(member, out_state.back);
                    } else {
                        fail_unknown(member);
                    }
                }
            }

            void parse_stencil_face(const yaml::Node& node, rhi::StencilFaceState& out_face) {
                if (!expect_map(node)) {
                    return;
                }

                for (const yaml::Node& member : node.children) {
                    if (member.key == "fail") {
                        read_enum(member, STENCIL_OPS, out_face.fail);
                    } else if (member.key == "depth_fail") {
                        read_enum(member, STENCIL_OPS, out_face.depth_fail);
                    } else if (member.key == "pass") {
                        read_enum(member, STENCIL_OPS, out_face.pass);
                    } else if (member.key == "compare") {
                        read_enum(member, COMPARE_OPS, out_face.compare);
                    } else {
                        fail_unknown(member);
                    }
                }
            }

            /** @brief One value applies to all color targets. A list has one element per target. */
            void parse_blend(const yaml::Node& node, std::vector<rhi::ColorTargetDesc>& out_targets) {
                if (node.kind != yaml::Kind::List) {
                    parse_blend_target(node, out_targets.front());
                    return;
                }

                if (node.children.empty() || node.children.size() > rhi::MAX_COLOR_TARGETS) {
                    fail(node, "expected one to " + std::to_string(rhi::MAX_COLOR_TARGETS) + " blend states");
                    return;
                }

                out_targets.assign(node.children.size(), {});
                for (usize i = 0; i < node.children.size(); ++i) {
                    parse_blend_target(node.children[i], out_targets[i]);
                }
            }

            void parse_blend_target(const yaml::Node& node, rhi::ColorTargetDesc& out_target) {
                if (node.kind == yaml::Kind::Scalar) {
                    parse_blend_mode(node, out_target.blend);
                    return;
                }

                if (!expect_map(node)) {
                    return;
                }

                // Factors refine the mode, wherever it appears in the map.
                rhi::BlendState& blend = out_target.blend;
                if (const yaml::Node* const mode = node.find("mode")) {
                    parse_blend_mode(*mode, blend);
                }

                for (const yaml::Node& member : node.children) {
                    if (member.key == "mode") {
                        continue;
                    }

                    if (member.key == "write_mask") {
                        parse_write_mask(member, out_target.write_mask);
                        continue;
                    }

                    blend.is_enabled = true;
                    if (member.key == "source_color") {
                        read_enum(member, BLEND_FACTORS, blend.source_color);
                    } else if (member.key == "destination_color") {
                        read_enum(member, BLEND_FACTORS, blend.destination_color);
                    } else if (member.key == "color_op") {
                        read_enum(member, BLEND_OPS, blend.color_op);
                    } else if (member.key == "source_alpha") {
                        read_enum(member, BLEND_FACTORS, blend.source_alpha);
                    } else if (member.key == "destination_alpha") {
                        read_enum(member, BLEND_FACTORS, blend.destination_alpha);
                    } else if (member.key == "alpha_op") {
                        read_enum(member, BLEND_OPS, blend.alpha_op);
                    } else {
                        fail_unknown(member);
                    }
                }
            }

            void parse_blend_mode(const yaml::Node& node, rhi::BlendState& out_blend) {
                using rhi::BlendFactor;
                if (node.value == "opaque") {
                    out_blend = {};
                } else if (node.value == "alpha") {
                    out_blend = {
                        .is_enabled        = true,
                        .source_color      = BlendFactor::SourceAlpha,
                        .destination_color = BlendFactor::OneMinusSourceAlpha,
                        .color_op          = rhi::BlendOp::Add,
                        .source_alpha      = BlendFactor::One,
                        .destination_alpha = BlendFactor::OneMinusSourceAlpha,
                        .alpha_op          = rhi::BlendOp::Add,
                    };
                } else if (node.value == "premultiplied") {
                    out_blend = {
                        .is_enabled        = true,
                        .source_color      = BlendFactor::One,
                        .destination_color = BlendFactor::OneMinusSourceAlpha,
                        .color_op          = rhi::BlendOp::Add,
                        .source_alpha      = BlendFactor::One,
                        .destination_alpha = BlendFactor::OneMinusSourceAlpha,
                        .alpha_op          = rhi::BlendOp::Add,
                    };
                } else if (node.value == "additive") {
                    out_blend = {
                        .is_enabled        = true,
                        .source_color      = BlendFactor::One,
                        .destination_color = BlendFactor::One,
                        .color_op          = rhi::BlendOp::Add,
                        .source_alpha      = BlendFactor::One,
                        .destination_alpha = BlendFactor::One,
                        .alpha_op          = rhi::BlendOp::Add,
                    };
                } else {
                    fail(
                        node,
                        "unknown blend mode '" + node.value + "', expected opaque, alpha, premultiplied or additive"
                    );
                }
            }

            /** @brief Any combination of the letters r, g, b and a, or none. */
            void parse_write_mask(const yaml::Node& node, Flags<rhi::ColorMask>& out_mask) {
                out_mask = {};
                if (node.value == "none") {
                    return;
                }

                constexpr std::string_view CHANNELS = "rgba";
                for (const char letter : node.value) {
                    const usize channel = CHANNELS.find(letter);
                    if (channel == std::string_view::npos) {
                        fail(node, "expected letters of rgba or none for 'write_mask'");
                        return;
                    }

                    out_mask |= Flags<rhi::ColorMask>::from_bits(static_cast<u8>(1u << channel));
                }

                if (out_mask.empty()) {
                    fail(node, "expected letters of rgba or none for 'write_mask'");
                }
            }

        private:
            const std::string& m_file;
            std::string        m_error;
        };

    } // namespace

    std::string parse_state(const std::string& file, const yaml::Node& node, StateDecl& out_state) {
        StateParser parser(file);
        parser.parse(node, out_state);
        return parser.get_error();
    }

} // namespace wmoge::shader_tools
