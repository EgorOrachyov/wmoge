// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include "spirv_internal.hpp"

#include "generator_internal.hpp"

#include <algorithm>
#include <cstring>
#include <map>

namespace wmoge::shader_tools {

    namespace {

        constexpr u32   MAGIC        = 0x0723'0203;
        constexpr usize HEADER_WORDS = 5;

        // Instructions and enumerants of the SPIR-V specification.
        constexpr u32 OP_SOURCE_CONTINUED = 2;
        constexpr u32 OP_NAME             = 5;
        constexpr u32 OP_LINE             = 8;
        constexpr u32 OP_EXECUTION_MODE   = 16;
        constexpr u32 OP_CAPABILITY       = 17;
        constexpr u32 OP_VARIABLE         = 59;
        constexpr u32 OP_DECORATE         = 71;
        constexpr u32 OP_NO_LINE          = 317;
        constexpr u32 OP_MODULE_PROCESSED = 330;

        constexpr u32 CAPABILITY_MESH_NV    = 5'266;
        constexpr u32 MODE_LOCAL_SIZE       = 17;
        constexpr u32 DECORATION_BINDING    = 33;
        constexpr u32 DECORATION_SET        = 34;
        constexpr u32 STORAGE_UNIFORM_CONST = 0;
        constexpr u32 STORAGE_UNIFORM       = 2;
        constexpr u32 STORAGE_PUSH_CONSTANT = 9;
        constexpr u32 STORAGE_BUFFER        = 12;

        struct Instruction {
            u32        opcode = 0;
            const u32* words  = nullptr; ///< Includes the first word with opcode and size.
            usize      count  = 0;
        };

        /** @brief Call the visitor for each instruction. Return false if the code is malformed. */
        template<typename Visitor>
        [[nodiscard]] bool visit_instructions(const std::vector<u32>& words, Visitor&& visitor) {
            if (words.size() < HEADER_WORDS || words[0] != MAGIC) {
                return false;
            }

            for (usize i = HEADER_WORDS; i < words.size();) {
                const usize count = words[i] >> 16;
                if (count == 0 || count > words.size() - i) {
                    return false;
                }

                visitor(Instruction{.opcode = words[i] & 0xFFFF, .words = &words[i], .count = count});
                i += count;
            }

            return true;
        }

        [[nodiscard]] std::vector<u32> to_words(const std::string& code) {
            std::vector<u32> words(code.size() / sizeof(u32));
            if (!words.empty()) {
                std::memcpy(words.data(), code.data(), words.size() * sizeof(u32));
            }

            return words;
        }

        struct Variable {
            u32         storage = 0;
            u32         set     = ~0u;
            u32         slot    = ~0u;
            std::string name;
        };

        [[nodiscard]] bool is_declared(const ShaderDecl& shader, const Variable& variable) {
            if (variable.storage == STORAGE_PUSH_CONSTANT) {
                return variable.name == CONSTANTS_NAME && !shader.constants.empty();
            }

            if (variable.set == 0) {
                return variable.slot < std::size(BINDLESS_NAMES) && variable.name == BINDLESS_NAMES[variable.slot];
            }

            return std::any_of(shader.bindings.begin(), shader.bindings.end(), [&](const BindingDecl& decl) {
                return decl.binding.set == variable.set && decl.binding.slot == variable.slot
                       && decl.name == variable.name;
            });
        }

    } // namespace

    std::string check_spirv(const ShaderDecl& shader, const std::string& code, std::array<u32, 3>& out_group_size) {
        out_group_size                       = {};
        bool                    uses_mesh_nv = false;
        std::map<u32, Variable> variables; // By result ID.
        const std::vector<u32>  words    = to_words(code);
        const bool              is_valid = visit_instructions(words, [&](const Instruction& instruction) {
            const u32* const operands = instruction.words;
            if (instruction.opcode == OP_NAME && instruction.count >= 3) {
                const char* const text  = reinterpret_cast<const char*>(operands + 2);
                const usize       limit = (instruction.count - 2) * sizeof(u32);
                variables[operands[1]].name.assign(text, std::find(text, text + limit, '\0'));
            } else if (instruction.opcode == OP_DECORATE && instruction.count == 4) {
                if (operands[2] == DECORATION_SET) {
                    variables[operands[1]].set = operands[3];
                } else if (operands[2] == DECORATION_BINDING) {
                    variables[operands[1]].slot = operands[3];
                }
            } else if (instruction.opcode == OP_VARIABLE && instruction.count >= 4) {
                variables[operands[2]].storage = operands[3] + 1; // Zero marks other IDs.
            } else if (instruction.opcode == OP_CAPABILITY && instruction.count == 2) {
                uses_mesh_nv = uses_mesh_nv || operands[1] == CAPABILITY_MESH_NV;
            } else if (instruction.opcode == OP_EXECUTION_MODE && instruction.count == 6
                       && operands[2] == MODE_LOCAL_SIZE) {
                out_group_size = {operands[3], operands[4], operands[5]};
            }
        });
        if (!is_valid) {
            return "the compiler returned malformed SPIR-V";
        }

        // The RHI requires VK_EXT_mesh_shader.
        if (uses_mesh_nv) {
            return "mesh shaders need DXC 1.7.2212 or newer. This version only supports the extension of NVIDIA";
        }

        for (auto& [id, variable] : variables) {
            if (variable.storage == 0) {
                continue;
            }

            --variable.storage;
            const bool is_resource = variable.storage == STORAGE_UNIFORM_CONST || variable.storage == STORAGE_UNIFORM
                                     || variable.storage == STORAGE_BUFFER || variable.storage == STORAGE_PUSH_CONSTANT;
            if (is_resource && !is_declared(shader, variable)) {
                return "'" + variable.name + "' is not declared in " + shader.name
                       + ".yaml. HLSL code cannot declare resources, constants or global variables";
            }
        }

        return {};
    }

    std::string strip_spirv(const std::string& code) {
        const std::vector<u32> words = to_words(code);
        std::string            result(code, 0, HEADER_WORDS * sizeof(u32));
        const bool             is_valid = visit_instructions(words, [&](const Instruction& instruction) {
            const bool is_debug = (instruction.opcode >= OP_SOURCE_CONTINUED && instruction.opcode <= OP_LINE)
                                  || instruction.opcode == OP_NO_LINE || instruction.opcode == OP_MODULE_PROCESSED;
            if (!is_debug) {
                result.append(reinterpret_cast<const char*>(instruction.words), instruction.count * sizeof(u32));
            }
        });
        return is_valid ? result : code;
    }

} // namespace wmoge::shader_tools
