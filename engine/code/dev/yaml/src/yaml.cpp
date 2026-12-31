// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: MIT
// -----------------------------------------------------------------------------

#include <wmoge/yaml/yaml.hpp>

#include <c4/yml/parse.hpp>
#include <c4/yml/tree.hpp>

#include <cstdlib>
#include <set>

/**
 * @file
 * The only source with C++ exceptions, because rapidyaml cannot return errors. None of them leaves this file.
 */
namespace wmoge::yaml {

    namespace {

        [[nodiscard]] std::string to_string(c4::csubstr text) {
            return {text.str, text.len};
        }

        [[noreturn]] void report_error(const char* message, usize size, c4::yml::Location location, void*) {
            std::string text(message, size);
            text.erase(text.find_last_not_of(std::string_view("\0\n ", 3)) + 1);
            throw Error{std::move(text), static_cast<u32>(location.line)};
        }

        void convert(const c4::yml::Parser& parser, const c4::yml::Tree& tree, usize id, Node& out_node) {
            out_node.line = static_cast<u32>(parser.location(tree, id).line) + 1;
            if (tree.has_key(id)) {
                out_node.key = to_string(tree.key(id));
            }

            if (tree.has_val(id)) {
                out_node.value  = to_string(tree.val(id));
                out_node.quoted = tree.is_val_quoted(id);
                return;
            }

            out_node.kind = tree.is_map(id) ? Kind::Map : Kind::List;
            std::set<std::string> keys;
            for (usize child = tree.first_child(id); child != c4::yml::NONE; child = tree.next_sibling(child)) {
                Node& node = out_node.children.emplace_back();
                convert(parser, tree, child, node);
                if (out_node.kind == Kind::Map && !keys.insert(node.key).second) {
                    throw Error{"duplicate key '" + node.key + "'", node.line};
                }
            }
        }

    } // namespace

    Error parse(const std::string& file, const std::string& text, Node& out_root) {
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
                return {"expected a map", 1};
            }

            convert(parser, tree, root, out_root);
        } catch (const Error& error) {
            return error;
        }

        return {};
    }

} // namespace wmoge::yaml
