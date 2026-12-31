// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include "yaml_internal.hpp"

#include <c4/yml/parse.hpp>
#include <c4/yml/tree.hpp>

#include <cstdlib>
#include <set>

/**
 * @file
 * The only source with C++ exceptions, because rapidyaml cannot return errors. None of them leaves this file.
 */
namespace wmoge::shader_tools {

    namespace {

        struct YamlError {
            std::string message;
            usize       line = 0;
        };

        [[nodiscard]] std::string to_string(c4::csubstr text) {
            return {text.str, text.len};
        }

        [[noreturn]] void report_error(const char* message, usize size, c4::yml::Location location, void*) {
            std::string text(message, size);
            text.erase(text.find_last_not_of(std::string_view("\0\n ", 3)) + 1);
            throw YamlError{std::move(text), location.line};
        }

        void convert(const c4::yml::Parser& parser, const c4::yml::Tree& tree, usize id, YamlNode& out_node) {
            out_node.line = static_cast<u32>(parser.location(tree, id).line) + 1;
            if (tree.has_key(id)) {
                out_node.key = to_string(tree.key(id));
            }

            if (tree.has_val(id)) {
                out_node.value = to_string(tree.val(id));
                return;
            }

            out_node.kind = tree.is_map(id) ? YamlKind::Map : YamlKind::List;
            std::set<std::string> keys;
            for (usize child = tree.first_child(id); child != c4::yml::NONE; child = tree.next_sibling(child)) {
                YamlNode& node = out_node.children.emplace_back();
                convert(parser, tree, child, node);
                if (out_node.kind == YamlKind::Map && !keys.insert(node.key).second) {
                    throw YamlError{"duplicate key '" + node.key + "'", node.line};
                }
            }
        }

    } // namespace

    std::string parse_yaml(const std::string& file, const std::string& text, YamlNode& out_root) {
        const c4::yml::Callbacks callbacks(
            nullptr,
            [](usize size, void*, void*) { return std::malloc(size); },
            [](void* memory, usize, void*) { std::free(memory); },
            report_error
        );
        try {
            c4::yml::Parser parser(callbacks, c4::yml::ParserOptions().locations(true));
            c4::yml::Tree   tree(callbacks);
            parser.parse_in_arena(c4::csubstr(file.data(), file.size()), c4::csubstr(text.data(), text.size()), &tree);
            tree.resolve();
            const usize root = tree.root_id();
            if (!tree.is_map(root)) {
                return file + ":1: error: expected a map";
            }

            convert(parser, tree, root, out_root);
        } catch (const YamlError& error) {
            return file + ":" + std::to_string(error.line) + ": error: " + error.message;
        }

        return {};
    }

} // namespace wmoge::shader_tools
