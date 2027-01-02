// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/cooking/asset_tool.hpp>

#include <wmoge/cooking/content_cooker.hpp>
#include <wmoge/cooking/package_writer.hpp>
#include <wmoge/core/config.hpp>
#include <wmoge/core/format.hpp>

#include <filesystem>
#include <map>
#include <ostream>

namespace wmoge::cooking {

    namespace {

        constexpr const char* USAGE =
            "usage: wmoge_asset_tool COMMAND PROJECT ...\n"
            "\n"
            "  scan PROJECT                    Check all asset files and update the index\n"
            "  import PROJECT SOURCE           Create asset files for a source, such as sources/walls/brick.png\n"
            "    --folder FOLDER               Folder below assets/ for new files\n"
            "    --importer NAME               Importer to use instead of the one for the extension\n"
            "  cook PROJECT ROOTS              Cook the contents of a roots file, such as game.wgroots\n"
            "  bake PROJECT SCENE              Cook one scene with its baked light, such as hospital\n"
            "  package PROJECT ROOTS OUTPUT    Cook and write packages to a folder\n"
            "    --name NAME                   Name of the package, game by default\n"
            "\n"
            "Options of all commands:\n"
            "  --root NAME=FOLDER              Further content root, such as that of a plugin\n"
            "  --target PLATFORM               Platform that uses the result, this one by default\n";

        using serialization_tools::Diagnostics;

        struct CommandLine {
            std::vector<std::string>                values;  ///< Command and its fixed arguments.
            std::multimap<std::string, std::string> options; ///< Without the dashes.

            [[nodiscard]] std::string get(const std::string& name, const std::string& fallback = {}) const {
                const auto it = options.find(name);
                return it != options.end() ? it->second : fallback;
            }
        };

        [[nodiscard]] StringView get_host_platform() {
#if defined(_WIN32)
            return "windows";
#elif defined(__APPLE__)
            return "macos";
#else
            return "linux";
#endif
        }

        [[nodiscard]] bool parse(Span<const std::string> arguments, CommandLine& out_line) {
            for (usize i = 0; i < arguments.size(); ++i) {
                if (!arguments[i].starts_with("--")) {
                    out_line.values.push_back(arguments[i]);
                } else if (i + 1 < arguments.size()) {
                    out_line.options.emplace(arguments[i].substr(2), arguments[i + 1]);
                    ++i;
                } else {
                    return false;
                }
            }

            const std::map<std::string, usize>
                       counts{{"scan", 2}, {"import", 3}, {"cook", 3}, {"bake", 3}, {"package", 4}};
            const auto it = out_line.values.empty() ? counts.end() : counts.find(out_line.values[0]);
            if (it == counts.end() || it->second != out_line.values.size()) {
                return false;
            }

            for (const auto& [name, value] : out_line.options) {
                const bool is_import  = it->first == "import" && (name == "folder" || name == "importer");
                const bool is_package = it->first == "package" && name == "name";
                if (name != "root" && name != "target" && !is_import && !is_package) {
                    return false;
                }
            }

            return true;
        }

        class AssetTool {
        public:
            AssetTool(const CommandLine& line, const AssetToolTypes& types, std::ostream& output, std::ostream& errors)
                : m_line(line),
                  m_types(types),
                  m_output(output),
                  m_errors(errors) {}

            [[nodiscard]] int run() {
                if (!open_roots()) {
                    return 1;
                }

                const std::string& command = m_line.values[0];
                const bool         is_ok   = command == "scan"     ? scan()
                                             : command == "import" ? import()
                                                                   : cook(command == "package");
                for (const Diagnostics& diagnostics : m_problems) {
                    m_errors << diagnostics.to_string();
                }

                return is_ok ? 0 : 1;
            }

        private:
            [[nodiscard]] bool
            add_root(const std::string& name, const std::string& folder, bool can_write, bool create) {
                const std::u8string native = std::filesystem::absolute(std::filesystem::path(folder)).u8string();
                const std::string   path(native.begin(), native.end());
                const Status        status = m_files.add_root({
                    .name              = name,
                    .folder            = path,
                    .access            = can_write ? io::RootAccess::ReadWrite : io::RootAccess::Read,
                    .create_if_missing = create,
                });
                if (!status) {
                    m_errors << fmt::format("cannot open the folder '{}': {}\n", folder, status);
                }

                return status.is_ok();
            }

            [[nodiscard]] bool open_roots() {
                if (const Status status = m_files.initialize({.max_files = 512}); !status) {
                    m_errors << fmt::format("cannot start: {}\n", status);
                    return false;
                }

                m_roots = {"project"};
                if (!add_root("project", m_line.values[1], true, false)) {
                    return false;
                }

                if (!m_types.engine.empty()) {
                    if (!add_root("engine", m_types.engine, false, false)) {
                        return false;
                    }

                    m_roots.emplace_back("engine");
                }

                const auto [first, last] = m_line.options.equal_range("root");
                for (auto it = first; it != last; ++it) {
                    const usize separator = it->second.find('=');
                    if (separator == std::string::npos) {
                        m_errors << "--root needs NAME=FOLDER\n";
                        return false;
                    }

                    const std::string name = it->second.substr(0, separator);
                    if (!add_root(name, it->second.substr(separator + 1), false, false)) {
                        return false;
                    }

                    m_roots.push_back(name);
                }

                return true;
            }

            [[nodiscard]] bool scan() {
                asset_tools::ContentIndex index;
                const bool                is_ok = update_index(m_files, m_types.types, m_roots, index, m_problems);
                m_output
                    << fmt::format("{} assets, {} files read\n", index.get_entries().size(), index.get_read_count());
                return is_ok;
            }

            [[nodiscard]] bool import() {
                asset_tools::ContentIndex index;
                if (!update_index(m_files, m_types.types, m_roots, index, m_problems)) {
                    return false;
                }

                const asset_tools::ImportRequest request{
                    .root     = m_roots[0],
                    .source   = m_line.values[2],
                    .folder   = m_line.get("folder"),
                    .importer = m_line.get("importer"),
                };
                asset_tools::ImportResult result;
                Diagnostics               diagnostics;
                const bool                is_ok = asset_tools::import_source(
                    m_files,
                    m_types.types,
                    m_types.importers,
                    index,
                    request,
                    result,
                    diagnostics
                );
                for (const std::string& path : result.created) {
                    m_output << "created " << path << '\n';
                }

                for (const std::string& path : result.kept) {
                    m_output << "kept " << path << '\n';
                }

                for (const std::string& path : result.missing) {
                    m_output << "missing in the source " << path << '\n';
                }

                m_problems.push_back(std::move(diagnostics));
                return is_ok;
            }

            [[nodiscard]] bool cook(bool is_package) {
                jobs::JobSystemDesc jobs_desc;
                jobs_desc.worker_mode       = jobs::WorkerMode::Shared;
                jobs_desc.allow_blocking_io = true;
                if (const Status status = m_jobs.initialize(jobs_desc); !status) {
                    m_errors << fmt::format("cannot start the workers: {}\n", status);
                    return false;
                }

                const bool            is_bake = m_line.values[0] == "bake";
                const ContentCookDesc desc{
                    .files         = m_files,
                    .jobs          = m_jobs,
                    .types         = m_types.types,
                    .importers     = m_types.importers,
                    .processors    = m_types.processors,
                    .content_roots = m_roots,
                    .roots_file    = is_bake ? std::string() : m_line.values[2],
                    .target        = m_line.get("target", std::string(get_host_platform())),
                    .check_blocks  = is_package,
                    .gpu           = m_types.gpu,
                    .scenes        = is_bake ? std::vector{m_line.values[2]} : std::vector<std::string>(),
                };
                ContentCookResult result;
                const bool        is_cooked = cook_content(desc, result, m_problems);
                m_output << fmt::format(
                    "{} assets cooked, {} from the cache\n",
                    result.assets.cooked_count,
                    result.assets.reused_count
                );
                if (!is_cooked || !is_package) {
                    return is_cooked;
                }

                const std::string name = m_line.get("name", "game");
                Diagnostics       diagnostics;
                const bool        is_ok =
                    add_root("output", m_line.values[3], true, true)
                    && write_package(m_files, result.assets.entries, result.names, "output:/", name, diagnostics);
                if (is_ok) {
                    m_output << fmt::format("{} assets packaged\n", result.assets.entries.size());
                }

                m_problems.push_back(std::move(diagnostics));
                return is_ok;
            }

        private:
            const CommandLine&       m_line;
            const AssetToolTypes&    m_types;
            std::ostream&            m_output;
            std::ostream&            m_errors;
            io::FileSystem           m_files;
            jobs::JobSystem          m_jobs;
            std::vector<std::string> m_roots;
            asset_tools::ProblemList m_problems;
        };

    } // namespace

    int run_asset_tool(
        Span<const std::string> arguments,
        const AssetToolTypes&   types,
        std::ostream&           output,
        std::ostream&           errors
    ) {
        CommandLine line;
        if (!parse(arguments, line)) {
            errors << USAGE;
            return 2;
        }

        return AssetTool(line, types, output, errors).run();
    }

} // namespace wmoge::cooking
