// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/yaml/yaml.hpp>

#include <c4/yml/parse.hpp>
#include <c4/yml/tree.hpp>

#include <cstdlib>
#include <set>
#include <utility>
#include <vector>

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

        [[nodiscard]] c4::yml::Callbacks make_callbacks() {
            return {
                nullptr,
                [](usize size, void*, void*) { return std::malloc(size); },
                [](void* memory, usize, void*) { std::free(memory); },
                report_error
            };
        }

        /** @brief Finds aliases that rapidyaml cannot resolve, because it reports them without a line or not at all. */
        class AliasChecker {
        public:
            AliasChecker(const c4::yml::Parser& parser, const c4::yml::Tree& tree)
                : m_parser(parser),
                  m_tree(tree) {}

            /** @brief Check a node and its children in the order of the file. */
            void check(usize id) {
                if (m_tree.is_key_ref(id) && to_string(m_tree.key(id)) != "<<") {
                    check_alias(id, to_string(m_tree.key_ref(id)));
                }

                if (m_tree.is_val_ref(id)) {
                    check_alias(id, to_string(m_tree.val_ref(id)));
                }

                if (m_tree.has_key_anchor(id)) {
                    m_anchors.emplace_back(to_string(m_tree.key_anchor(id)), c4::yml::NONE);
                }

                if (m_tree.has_val_anchor(id)) {
                    m_anchors.emplace_back(to_string(m_tree.val_anchor(id)), id);
                }

                for (usize child = m_tree.first_child(id); child != c4::yml::NONE; child = m_tree.next_sibling(child)) {
                    check(child);
                }
            }

        private:
            void check_alias(usize id, const std::string& name) const {
                const u32 line = static_cast<u32>(m_parser.location(m_tree, id).line) + 1;
                for (auto anchor = m_anchors.rbegin(); anchor != m_anchors.rend(); ++anchor) {
                    if (anchor->first != name) {
                        continue;
                    }

                    for (usize parent = m_tree.parent(id); parent != c4::yml::NONE; parent = m_tree.parent(parent)) {
                        if (parent == anchor->second) {
                            throw Error{"alias '" + name + "' contains itself", line};
                        }
                    }

                    return;
                }

                throw Error{"unknown alias '" + name + "'", line};
            }

        private:
            const c4::yml::Parser&                     m_parser;
            const c4::yml::Tree&                       m_tree;
            std::vector<std::pair<std::string, usize>> m_anchors; ///< Names and values so far. No value for a key.
        };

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
        // Some checks of rapidyaml ignore the callbacks of the tree. The default of the global ones ends the program.
        static const c4::yml::Callbacks callbacks = [] {
            const c4::yml::Callbacks result = make_callbacks();
            c4::yml::set_callbacks(result);
            return result;
        }();
        try {
            c4::yml::Parser parser(callbacks, c4::yml::ParserOptions().locations(true));
            c4::yml::Tree   tree(callbacks);
            parser.parse_in_arena(c4::csubstr(file.data(), file.size()), c4::csubstr(text.data(), text.size()), &tree);
            AliasChecker(parser, tree).check(tree.root_id());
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
