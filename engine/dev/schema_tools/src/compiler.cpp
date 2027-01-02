// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/schema_tools/compiler.hpp>

#include "generator_internal.hpp"

#include <wmoge/core/types.hpp>

#include <algorithm>
#include <cctype>
#include <iostream>
#include <sstream>

namespace wmoge::schema_tools {

    namespace detail {

        /** @brief Return whether a file is inside a directory. */
        [[nodiscard]] bool is_below(const fs::path& file, const fs::path& directory) {
            std::error_code ec;
            const auto      relative = file.lexically_relative(fs::weakly_canonical(directory, ec));
            return !relative.empty() && *relative.begin() != "..";
        }

        /** @brief Schema files and types of one compilation. */
        struct Module {
            const Options&       options;
            Resolver             resolver{};
            std::map<Text, Text> files;      ///< Module of each parsed file, including imports.
            std::set<Text>       visiting;   ///< Files being parsed, which detects cycles.
            std::map<u64, Text>  identities; ///< Full type names by hash.
            std::set<Text>       names;      ///< Full names of all types and members.
            std::set<Text>       aliases;    ///< Previous full names from `was`.

            /** @brief Return whether the compiled module owns a type or file, so that it generates its code. */
            [[nodiscard]] bool is_own(const Text& file) const { return files.at(file) == options.module; }

            /** @brief Find the schemas of another module, or null if they are unknown. */
            [[nodiscard]] const ModuleSchemas* find_module(const Text& name) const {
                for (const ModuleSchemas& other : options.modules) {
                    if (other.name == name) {
                        return &other;
                    }
                }

                return nullptr;
            }

            /** @brief Find the file of an import. Return an empty diagnostic on success. */
            Text locate(const Import& item, const fs::path& importer, const Text& owner, fs::path& out_path) const {
                std::error_code ec;
                if (item.module.empty()) {
                    out_path = fs::canonical(importer.parent_path() / item.path, ec);
                    if (ec || !fs::is_regular_file(out_path, ec)) {
                        return item.location + ": missing import " + item.path;
                    }

                    for (const ModuleSchemas& other : options.modules) {
                        if (other.name != owner && is_below(out_path, other.directory)) {
                            return item.location + ": use <" + other.name + "/...> for a file of another module";
                        }
                    }

                    return {};
                }

                const Text name = item.module + "/" + item.path;
                if (item.module == owner) {
                    return item.location + ": use quotes for a file of the same module: " + name;
                }

                // Imported files were already checked with their own module.
                const ModuleSchemas* const other = find_module(item.module);
                if (!other || (owner == options.module && !other->is_direct)) {
                    return item.location + ": " + owner + " has no public dependency with schemas named " + item.module;
                }

                out_path = fs::canonical(other->directory / item.path, ec);
                if (ec || !fs::is_regular_file(out_path, ec) || !is_below(out_path, other->directory)) {
                    return item.location + ": missing import " + name;
                }

                return {};
            }

            /** @brief Parse a file of a module and its imports. Return an empty diagnostic on success. */
            Text parse(fs::path path, const Text& owner) {
                std::error_code ec;
                const auto      resolved = fs::canonical(path, ec);
                if (ec) {
                    return path.string() + ": cannot open schema: " + ec.message();
                }

                path = resolved;
                Parser p;
                p.file = path.generic_string();
                if (!files.emplace(p.file, owner).second) {
                    return {};
                }

                visiting.insert(p.file);
                p.input = read_file(path);
                p.parse();
                if (!p.error.empty()) {
                    return p.error;
                }

                for (const auto& item : p.imports) {
                    fs::path imported;
                    if (auto error = locate(item, path, owner, imported); !error.empty()) {
                        return error;
                    }

                    if (visiting.contains(imported.generic_string())) {
                        return item.location + ": cyclic schema import " + item.path;
                    }

                    resolver.imports[p.file].insert(imported.generic_string());
                    auto error = parse(imported, item.module.empty() ? owner : item.module);
                    if (!error.empty()) {
                        return error;
                    }
                }

                visiting.erase(p.file);
                for (auto& d : p.declarations) {
                    auto full = d.get_full_name();
                    if (!identities.emplace(hash_text(full), full).second) {
                        return d.location + ": duplicate or colliding type " + full;
                    }

                    resolver.types.emplace(full, std::move(d));
                }

                return {};
            }

            /** @brief Record a name and its previous one. Return false if that is invalid or taken. */
            bool remember(const Text& prefix, const Text& name, const Attributes& attrs) {
                names.insert(prefix + name);
                if (attrs.contains("was")) {
                    const auto& value = attrs.at("was").front();
                    auto        old   = value.substr(1, value.size() - 2);
                    return is_identifier(old) && aliases.insert(prefix + old).second;
                }

                return true;
            }
        };

        /** @brief Output names and types of one schema file. */
        struct SchemaFile {
            Text                     stem;  ///< Path below the schema root without extension.
            Text                     scope; ///< C++ namespace of the tables.
            std::vector<const Decl*> types;
        };

        /** @brief First line of every generated file. */
        constexpr auto SCHEMA_MARKER = "// Generated by wmoge_schema_compiler.";

        /** @brief Convert a path segment to a namespace. Escape names that are not identifiers. */
        Text scope_segment(const Text& name) {
            if (is_identifier(name) && !name.starts_with("path_")) {
                return name;
            }

            constexpr char digits[] = "0123456789abcdef";
            Text           escaped  = "path_";
            for (char c : name) {
                const auto value = static_cast<u8>(c);
                escaped += digits[value >> 4];
                escaped += digits[value & 15];
            }

            return escaped;
        }

        /** @brief Return the enclosing `schemas` directory, or the common directory if there is none. */
        fs::path schema_root(const std::set<Text>& files) {
            auto root = fs::path(*files.begin()).parent_path();
            for (const auto& file : files) {
                while (!root.empty()) {
                    const auto relative = fs::path(file).lexically_relative(root);
                    if (!relative.empty() && *relative.begin() != "..") {
                        break;
                    }

                    if (root == root.root_path()) {
                        return {};
                    }

                    root = root.parent_path();
                }
            }

            for (auto dir = root; dir != dir.root_path(); dir = dir.parent_path()) {
                if (dir.filename() == "schemas") {
                    return dir;
                }
            }

            return root;
        }

        /** @brief Collect what a field needs from other modules: the header of a value, or the class of a reference. */
        void add_external_types(const Module& module, const Shape& shape, Declaration& out_context) {
            for (const Shape& element : shape.args) {
                add_external_types(module, element, out_context);
            }

            if (shape.target.empty()) {
                return;
            }

            const Decl& type = module.resolver.types.at(shape.target);
            if (module.is_own(type.file)) {
                return;
            }

            if (shape.name == "ref") {
                out_context.classes[type.space].insert(type.name);
                return;
            }

            const ModuleSchemas& owner = *module.find_module(module.files.at(type.file));
            std::error_code      ec;
            auto stem = fs::path(type.file).lexically_relative(fs::weakly_canonical(owner.directory, ec));
            out_context.includes.insert(owner.name + "/" + stem.replace_extension().generic_string());
        }

        /** @brief Generate the contents of all C++ files. Return an empty diagnostic on success. */
        Text generate_files(Module& module, const Options& options, std::map<fs::path, Text>& outputs) {
            std::set<Text> own_files;
            for (const auto& [file, owner] : module.files) {
                if (module.is_own(file)) {
                    own_files.insert(file);
                }
            }

            const auto root = schema_root(own_files);
            if (root.empty()) {
                return "schema inputs need a common directory";
            }

            std::map<Text, SchemaFile> files;
            std::set<Text>             paths;
            for (const auto& file : own_files) {
                auto relative = fs::path(file).lexically_relative(root);
                if (relative.extension() != ".wgschema") {
                    return file + ": expected .wgschema";
                }

                relative.replace_extension();
                auto& unit = files[file];
                unit.stem  = relative.generic_string();
                if (unit.stem.find_first_of("<>\r\n\\") != Text::npos) {
                    return file + ": invalid include path";
                }

                auto key = unit.stem;
                std::transform(key.begin(), key.end(), key.begin(), [](char c) {
                    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                });
                if (key == "registration" || !paths.insert(key).second || !paths.insert(key + "_source").second) {
                    return file + ": generated filename collision";
                }

                unit.scope = "generated::" + options.module;
                for (const auto& part : relative) {
                    unit.scope += "::" + scope_segment(part.string());
                }
            }

            for (const Decl* type : module.resolver.sorted) {
                if (module.is_own(type->file)) {
                    files.at(type->file).types.push_back(type);
                }
            }

            const auto         headers = options.output / "include" / "wmoge" / options.module;
            const auto         src     = options.output / "src";
            std::ostringstream registration;
            std::ostringstream groups;
            for (const auto& [file, unit] : files) {
                Generator   generator{.resolver = module.resolver};
                Declaration context;
                context.module        = options.module;
                context.stem          = unit.stem;
                context.scope         = unit.scope;
                context.export_macro  = options.export_macro.empty() ? "WG_SCHEMA_EXPORT" : options.export_macro;
                context.export_header = options.export_header;
                for (const Decl* type : unit.types) {
                    for (const Member& member : type->members) {
                        add_external_types(module, member.shape, context);
                    }
                }

                for (const auto& dependency : module.resolver.imports[file]) {
                    if (!module.is_own(dependency)) {
                        continue;
                    }

                    const auto& imported = files.at(dependency);
                    context.includes.insert(options.module + "/" + imported.stem);
                    for (const Decl* type : imported.types) {
                        generator.records.emplace(
                            type->get_full_name(),
                            type->order.empty() ? "{}" : "::wmoge::schema::" + imported.scope + "::fields_" + type->name
                        );
                    }
                }

                generator.generate(context, unit.types);
                outputs.emplace(headers / (unit.stem + ".generated.hpp"), generator.runtime.str());
                outputs.emplace(headers / (unit.stem + "_source.generated.hpp"), generator.source.str());
                outputs.emplace(src / (unit.stem + ".generated.cpp"), generator.tables.str());
                if (!unit.types.empty()) {
                    registration << "#include <wmoge/" << options.module << "/" << unit.stem << ".generated.hpp>\n";
                    groups << "            " << unit.scope << "::types,\n";
                }
            }

            registration << "\nnamespace wmoge::schema {\n\n"
                         << "    Status register_" << options.module << "(TypeRegistry& registry) noexcept {\n"
                         << "        constexpr Span<const Type> tables[] = {\n"
                         << groups.str() << "        };\n        return registry.add_module(tables);\n    }\n\n"
                         << "} // namespace wmoge::schema\n";
            outputs.emplace(src / "registration.generated.cpp", registration.str());
            for (auto& [path, content] : outputs) {
                content.insert(0, Text(SCHEMA_MARKER) + "\n");
            }

            return {};
        }

    } // namespace detail

    std::string compile(const Options& options) {
        using namespace detail;
        if (!is_identifier(options.module)) {
            return "invalid module name";
        }

        Module module{.options = options};
        auto&  resolver = module.resolver;
        for (const auto& input : options.inputs) {
            auto error = module.parse(input, options.module);
            if (!error.empty()) {
                return error;
            }
        }

        if (std::none_of(resolver.types.begin(), resolver.types.end(), [&](const auto& item) {
                return module.is_own(item.second.file);
            })) {
            return "expected a schema declaration";
        }

        for (auto& [key, d] : resolver.types) {
            if (!resolver.layout(d)) {
                return resolver.error.empty() ? d.location + ": invalid declaration " + key : resolver.error;
            }

            if (d.kind == "asset" && resolver.types.contains(key + "Desc")) {
                return d.location + ": conflicting asset description type";
            }

            if ((d.split || d.kind == "asset") && resolver.types.contains(key + "Source")) {
                return d.location + ": conflicting editable type";
            }

            if (!module.is_own(d.file)) {
                continue;
            }

            if (!module.remember(d.space + ".", d.name, d.attributes)) {
                return d.location + ": invalid or duplicate previous name";
            }

            Text old_prefix;
            if (d.attributes.contains("was")) {
                const auto& old = d.attributes.at("was").front();
                old_prefix      = d.space + "." + old.substr(1, old.size() - 2) + ".";
            }

            for (const auto& m : d.members) {
                if (!module.remember(key + ".", m.name, m.attributes)) {
                    return m.location + ": invalid or duplicate previous name";
                }

                if (!old_prefix.empty()) {
                    module.aliases.insert(old_prefix + m.name);
                    if (m.attributes.contains("was")) {
                        const auto& old = m.attributes.at("was").front();
                        module.aliases.insert(old_prefix + old.substr(1, old.size() - 2));
                    }
                }
            }
        }

        for (const auto& alias : module.aliases) {
            if (module.names.contains(alias)) {
                return "previous name still in use: " + alias;
            }
        }

        std::map<fs::path, Text> outputs;
        if (auto error = generate_files(module, options, outputs); !error.empty()) {
            return error;
        }

        auto               headers  = options.output / "include" / "wmoge" / options.module;
        auto               manifest = options.output / "registration.names";
        std::istringstream previous(read_file(manifest));
        Text               name;
        Text               names;
        while (std::getline(previous, name)) {
            if (!module.names.contains(name) && !module.aliases.contains(name)) {
                std::cerr << "warning: removed " << name << " without was\n";
            }
        }

        for (const auto& n : module.names) {
            names += n + "\n";
        }

        outputs.emplace(manifest, names);
        if (options.check) {
            for (const auto& directory : {headers, options.output / "src"}) {
                std::error_code ec;
                for (fs::recursive_directory_iterator it(directory, ec), end; it != end && !ec; it.increment(ec)) {
                    const auto& file     = *it;
                    const auto  filename = file.path().filename().string();
                    if ((filename.ends_with(".generated.hpp") || filename.ends_with(".generated.cpp"))
                        && !outputs.contains(file.path())) {
                        std::ifstream input(file.path());
                        Text          marker;
                        if (std::getline(input, marker) && marker == SCHEMA_MARKER) {
                            return "unexpected generated file " + file.path().string();
                        }
                    }
                }

                if (ec && ec != std::errc::no_such_file_or_directory) {
                    return directory.string() + ": " + ec.message();
                }
            }
        }

        for (const auto& [path, content] : outputs) {
            if (read_file(path) == content) {
                continue;
            }

            if (options.check) {
                return "stale or missing " + path.string();
            }

            std::error_code ec;
            fs::create_directories(path.parent_path(), ec);
            if (ec) {
                return path.string() + ": " + ec.message();
            }

            std::ofstream out(path, std::ios::binary);
            out << content;
            out.close();
            if (!out) {
                return "cannot write " + path.string();
            }
        }

        return {};
    }

} // namespace wmoge::schema_tools
