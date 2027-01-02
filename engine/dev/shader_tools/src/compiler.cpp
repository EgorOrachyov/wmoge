// -----------------------------------------------------------------------------
// WMOGE - Write My Own Game Engine
// Copyright (c) 2026 Egor Orachyov
// SPDX-License-Identifier: LicenseRef-WMOGE-1.0
// -----------------------------------------------------------------------------

#include <wmoge/shader_tools/compiler.hpp>

#include "dxc_internal.hpp"
#include "files_internal.hpp"
#include "generator_internal.hpp"
#include "library_writer_internal.hpp"
#include "spirv_internal.hpp"

#include <wmoge/core/checksum.hpp>
#include <wmoge/core/span.hpp>
#include <wmoge/shader_tools/template_compiler.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <set>
#include <sstream>
#include <thread>

namespace wmoge::shader_tools {

    namespace {

        /** @brief Increase to invalidate all cached code after a change to the tool. */
        constexpr const char* CACHE_VERSION = "wmoge shader cache 1";

        /** @brief One stage of one variant. */
        struct Job {
            const ShaderDecl*               shader       = nullptr;
            const std::string*              source       = nullptr;
            const std::vector<IncludeFile>* includes     = nullptr;
            usize                           pass         = 0;
            u32                             variant      = 0;
            usize                           stage        = 0;
            bool                            was_compiled = false;
            f64                             seconds      = 0;
            CompiledStage                   result;
            std::string                     error;
        };

        /** @brief Return the quoted name of an #include directive, or an empty view. */
        [[nodiscard]] std::string_view find_include(std::string_view line) {
            const auto skip_spaces = [&] { line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size())); };
            const auto skip        = [&](std::string_view text) {
                skip_spaces();
                if (!line.starts_with(text)) {
                    return false;
                }

                line.remove_prefix(text.size());
                return true;
            };
            if (!skip("#") || !skip("include") || !skip("\"")) {
                return {};
            }

            return line.substr(0, line.find('"'));
        }

        /**
         * @brief Read all files that the code can include, whatever its conditions are.
         * A missing file is an error only if the compiler asks for it.
         */
        void collect_includes(
            const std::string&                        file,
            const std::string&                        text,
            const std::vector<std::filesystem::path>& directories,
            std::map<std::string, std::string>&       out_files
        ) {
            std::istringstream input(text);
            for (std::string line; std::getline(input, line);) {
                const std::string name(find_include(line));
                if (name.empty()) {
                    continue;
                }

                std::vector<std::filesystem::path> candidates = {from_utf8(file).parent_path() / from_utf8(name)};
                for (const std::filesystem::path& directory : directories) {
                    candidates.push_back(directory / from_utf8(name));
                }

                for (const std::filesystem::path& candidate : candidates) {
                    const std::string path = to_utf8(candidate);
                    if (out_files.contains(path)) {
                        break;
                    }

                    std::string contents;
                    if (read_file(candidate, contents)) {
                        const std::string& stored = out_files.emplace(path, std::move(contents)).first->second;
                        collect_includes(path, stored, directories, out_files);
                        break;
                    }
                }
            }
        }

        [[nodiscard]] const char* get_profile(rhi::ShaderStage stage) {
            switch (stage) {
                case rhi::ShaderStage::Vertex:
                    return "vs_6_6";
                case rhi::ShaderStage::Pixel:
                    return "ps_6_6";
                case rhi::ShaderStage::Compute:
                    return "cs_6_6";
                case rhi::ShaderStage::Mesh:
                    return "ms_6_6";
            }

            return "";
        }

        [[nodiscard]] std::vector<std::string> make_arguments(const Job& job, const BuildOptions& options) {
            const PassDecl&          pass      = job.shader->passes[job.pass];
            const StageDecl&         stage     = pass.stages[job.stage];
            std::vector<std::string> arguments = {
                "-T",
                get_profile(stage.stage),
                "-E",
                stage.entry_point,
                "-spirv",
                "-fspv-target-env=vulkan1.3",
                "-fvk-use-scalar-layout",
                "-Zpr",
                "-HV",
                "2021",
                "-WX",
                "-Wundef", // Finds options that the pass does not use.
                pass.optimizes ? "-O3" : "-Od",
            };
            if (!options.strip) {
                arguments.push_back("-Zi");
            }

            for (const usize option : pass.options) {
                const u32 value = get_option_value(*job.shader, pass, option, job.variant);
                arguments.push_back("-D");
                arguments.push_back(job.shader->options[option].name + "=" + std::to_string(value));
            }

            return arguments;
        }

        [[nodiscard]] std::string to_hex(u64 value) {
            std::ostringstream text;
            text.width(16);
            text.fill('0');
            text << std::hex << value;
            return text.str();
        }

        [[nodiscard]] u64 compute_text_hash(const std::string& text) {
            return compute_checksum(std::as_bytes(Span<const char>(text)));
        }

        [[nodiscard]] std::string get_file_name(const std::string& path) {
            return path.substr(path.rfind('/') + 1);
        }

        /** @brief 128 bits over everything that affects the result. */
        [[nodiscard]] std::string
        make_cache_key(const Job& job, const std::vector<std::string>& arguments, const std::string& compiler) {
            std::string text = std::string(CACHE_VERSION) + "\n" + compiler + "\n";
            for (const std::string& argument : arguments) {
                text += argument + "\n";
            }

            // Paths are part of the debug information.
            text += to_utf8(job.shader->path) + "\n" + *job.source;
            for (const IncludeFile& include : *job.includes) {
                text += "\n" + include.path + " " + std::to_string(include.text.size()) + "\n" + include.text;
            }

            const u64 first = compute_text_hash(text);
            text += "second half";
            return to_hex(first) + to_hex(compute_text_hash(text));
        }

        /** @brief A cached file is its checksum followed by the code. */
        [[nodiscard]] bool read_cache(const std::filesystem::path& path, std::string& out_code) {
            std::string contents;
            u64         checksum = 0;
            if (!read_file(path, contents) || contents.size() < sizeof(checksum)) {
                return false;
            }

            std::memcpy(&checksum, contents.data(), sizeof(checksum));
            out_code = contents.substr(sizeof(checksum));
            return checksum == compute_text_hash(out_code);
        }

        void write_cache(const std::filesystem::path& path, const std::string& code) {
            const u64   checksum = compute_text_hash(code);
            std::string contents(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
            contents += code;
            static_cast<void>(write_file(path, contents)); // A missing entry only costs time.
        }

        void run_job(Job& job, const DxcCompiler& compiler, const BuildOptions& options) {
            const auto                     start     = std::chrono::steady_clock::now();
            const std::vector<std::string> arguments = make_arguments(job, options);
            const std::filesystem::path    cached =
                options.cache_directory / (make_cache_key(job, arguments, compiler.get_version()) + ".spv");
            std::filesystem::path hlsl = job.shader->path;
            const std::string     file = to_utf8(hlsl.replace_extension(".hlsl"));
            std::string           code;
            const bool            has_cache = !options.cache_directory.empty();
            const bool            is_cached = has_cache && read_cache(cached, code);
            if (!is_cached) {
                DxcInput input{.file = file, .source = *job.source, .arguments = arguments};
                for (const std::filesystem::path& directory : options.include_directories) {
                    input.arguments.push_back("-I");
                    input.arguments.push_back(to_utf8(directory));
                }

                job.was_compiled = true;
                job.error        = compiler.compile(input, *job.includes, code);
            }

            if (job.error.empty()) {
                if (const std::string error = check_spirv(*job.shader, code, job.result.group_size); !error.empty()) {
                    job.error = file + ": error: " + error;
                }
            }

            if (job.error.empty()) {
                if (!is_cached && has_cache) {
                    write_cache(cached, code);
                }

                job.result.code = options.strip ? strip_spirv(code) : std::move(code);
            }

            job.seconds = std::chrono::duration<f64>(std::chrono::steady_clock::now() - start).count();
        }

        void run_jobs(std::vector<Job>& jobs, const DxcCompiler& compiler, const BuildOptions& options) {
            const usize limit = options.thread_count != 0 ? options.thread_count : std::thread::hardware_concurrency();
            const usize count = std::min(std::max<usize>(limit, 1), jobs.size());

            std::atomic<usize>       next = 0;
            std::vector<std::thread> threads;
            for (usize i = 0; i < count; ++i) {
                threads.emplace_back([&] {
                    for (usize job = next.fetch_add(1); job < jobs.size(); job = next.fetch_add(1)) {
                        run_job(jobs[job], compiler, options);
                    }
                });
            }

            for (std::thread& thread : threads) {
                thread.join();
            }
        }

        /** @brief The committed files must match, because the C++ code was compiled with them. */
        [[nodiscard]] std::string check_generated(const ShaderSet& shaders, const BuildOptions& options) {
            for (const auto& [name, shader] : shaders) {
                const std::pair<std::filesystem::path, std::string> files[] = {
                    {options.generated / get_hlsl_path(shader), generate_hlsl(shader)},
                    {options.generated / get_cpp_path(options.name, shader), generate_cpp(options.name, shader)},
                };
                for (const auto& [path, expected] : files) {
                    std::string contents;
                    if (!read_file(path, contents) || contents != expected) {
                        return to_utf8(path) + ": error: the file is outdated. Generate the shader code first";
                    }
                }
            }

            return {};
        }

        /** @brief HLSL code of one shader with everything it can include. */
        struct SourceFile {
            std::string              text;
            std::vector<IncludeFile> includes;
        };

        [[nodiscard]] std::string read_sources(
            const ShaderSet&                   shaders,
            const BuildOptions&                options,
            std::map<std::string, SourceFile>& out_sources
        ) {
            for (const auto& [name, shader] : shaders) {
                if (shader.passes.empty()) {
                    continue;
                }

                std::filesystem::path path = shader.path;
                path.replace_extension(".hlsl");
                SourceFile& source = out_sources[name];
                if (!read_file(path, source.text)) {
                    return to_utf8(path) + ": error: cannot open the shader code";
                }

                std::map<std::string, std::string> files;
                collect_includes(to_utf8(path), source.text, options.include_directories, files);
                for (auto& [file, text] : files) {
                    source.includes.push_back({.path = file, .text = std::move(text)});
                }
            }

            return {};
        }

        /** @brief List all stages of all variants. */
        [[nodiscard]] std::vector<Job>
        make_jobs(const ShaderSet& shaders, const std::map<std::string, SourceFile>& sources) {
            std::vector<Job> jobs;
            for (const auto& [name, shader] : shaders) {
                for (usize pass = 0; pass < shader.passes.size(); ++pass) {
                    const PassDecl& decl = shader.passes[pass];
                    for (u32 variant = 0; variant < decl.variants.size(); ++variant) {
                        for (usize stage = 0; decl.variants[variant] && stage < decl.stages.size(); ++stage) {
                            Job& job     = jobs.emplace_back();
                            job.shader   = &shader;
                            job.source   = &sources.at(name).text;
                            job.includes = &sources.at(name).includes;
                            job.pass     = pass;
                            job.variant  = variant;
                            job.stage    = stage;
                        }
                    }
                }
            }

            return jobs;
        }

        /** @brief Join the diagnostics or create the library from the results. */
        [[nodiscard]] std::string
        finish_jobs(const ShaderSet& shaders, std::vector<Job>& jobs, std::string& out_bytes) {
            // Variants usually fail with the same message.
            std::set<std::string> known_errors;
            std::string           errors;
            for (const Job& job : jobs) {
                if (!job.error.empty() && known_errors.insert(job.error).second) {
                    errors += job.error + (job.error.ends_with('\n') ? "" : "\n");
                }
            }

            if (!errors.empty()) {
                return errors;
            }

            CompiledStages stages;
            for (Job& job : jobs) {
                stages.emplace(StageKey{job.shader->name, job.pass, job.variant, job.stage}, std::move(job.result));
            }

            return write_library(shaders, stages, out_bytes);
        }

        void report_passes(const std::vector<Job>& jobs, BuildReport& out_report) {
            for (const Job& job : jobs) {
                const PassDecl&   pass = job.shader->passes[job.pass];
                const std::string name = job.shader->name + "." + pass.name;
                if (out_report.passes.empty() || out_report.passes.back().name != name) {
                    PassReport& report = out_report.passes.emplace_back();
                    report.name        = name;
                    report.variant_count =
                        static_cast<u32>(std::count(pass.variants.begin(), pass.variants.end(), true));
                }

                PassReport& report = out_report.passes.back();
                ++report.stage_count;
                report.compiled += job.was_compiled ? 1 : 0;
                report.seconds += job.seconds;
            }
        }

    } // namespace

    std::string generate(const GenerateOptions& options) {
        ShaderSet shaders;
        if (std::string error = load_declarations(options.inputs, shaders); !error.empty()) {
            return error;
        }

        std::map<std::filesystem::path, std::string> outputs;
        for (const auto& [name, shader] : shaders) {
            outputs.emplace(options.output / get_hlsl_path(shader), generate_hlsl(shader));
            outputs.emplace(options.output / get_cpp_path(options.name, shader), generate_cpp(options.name, shader));
        }

        for (const auto& [path, contents] : outputs) {
            if (options.check) {
                std::string current;
                if (!read_file(path, current) || current != contents) {
                    return to_utf8(path) + ": error: outdated or missing";
                }
            } else if (std::string error = write_file(path, contents); !error.empty()) {
                return error;
            }
        }

        if (!options.check) {
            return {};
        }

        const std::filesystem::path folders[] = {
            options.output / "shaders",
            options.output / "include" / "wmoge" / options.name / "shaders",
        };
        for (const std::filesystem::path& folder : folders) {
            std::error_code error;
            for (std::filesystem::directory_iterator it(folder, error), end; it != end && !error; it.increment(error)) {
                const std::string file = it->path().filename().string();
                if ((file.ends_with(HLSL_SUFFIX) || file.ends_with(CPP_SUFFIX)) && !outputs.contains(it->path())) {
                    return to_utf8(it->path()) + ": error: unexpected generated file";
                }
            }
        }

        return {};
    }

    std::string build(const BuildOptions& in_options, BuildReport& out_report) {
        BuildOptions options = in_options;
        options.include_directories.insert(options.include_directories.begin(), options.generated / "shaders");

        ShaderSet shaders;
        if (std::string error = load_declarations(options.inputs, shaders); !error.empty()) {
            return error;
        }

        if (std::string error = check_generated(shaders, options); !error.empty()) {
            return error;
        }

        std::map<std::string, SourceFile> sources;
        if (std::string error = read_sources(shaders, options, sources); !error.empty()) {
            return error;
        }

        DxcCompiler compiler;
        if (std::string error = compiler.load(options.dxc); !error.empty()) {
            return error;
        }

        std::vector<Job> jobs = make_jobs(shaders, sources);
        run_jobs(jobs, compiler, options);
        out_report.compiler = compiler.get_version();
        report_passes(jobs, out_report);

        std::string bytes;
        if (std::string error = finish_jobs(shaders, jobs, bytes); !error.empty()) {
            return error;
        }

        return write_file(options.output, bytes);
    }

    struct TemplateCompiler::Impl {
        BuildOptions                      options;
        ShaderSet                         shaders;
        std::map<std::string, SourceFile> sources;
        DxcCompiler                       compiler;
        std::string                       compiler_error;
    };

    TemplateCompiler::TemplateCompiler()
        : m_impl(std::make_unique<Impl>()) {}

    TemplateCompiler::~TemplateCompiler() = default;

    std::string TemplateCompiler::open(const TemplateOptions& in_options) {
        *m_impl               = {};
        BuildOptions& options = m_impl->options;
        options.name          = in_options.name;
        options.generated     = in_options.generated;
        options.inputs        = in_options.inputs;
        options.strip         = true;
        options.include_directories.push_back(options.generated / "shaders");
        options.include_directories.insert(
            options.include_directories.end(),
            in_options.include_directories.begin(),
            in_options.include_directories.end()
        );
        if (std::string error = load_declarations(options.inputs, m_impl->shaders); !error.empty()) {
            return error;
        }

        if (std::string error = check_generated(m_impl->shaders, options); !error.empty()) {
            return error;
        }

        if (std::string error = read_sources(m_impl->shaders, options, m_impl->sources); !error.empty()) {
            return error;
        }

        m_impl->compiler_error = m_impl->compiler.load(in_options.dxc);
        return {};
    }

    u64 TemplateCompiler::get_hash(const std::vector<std::string>& shaders) const {
        // Only names are part of the hash, because the same files can be in different folders.
        std::string text = std::string(CACHE_VERSION) + "\n" + m_impl->compiler.get_version();
        const auto  add  = [&](const std::string& name, const std::string& contents) {
            text += "\n" + name + " " + std::to_string(contents.size()) + "\n" + contents;
        };
        for (const std::string& name : shaders) {
            const auto source = m_impl->sources.find(name);
            if (source == m_impl->sources.end()) {
                add(name, "unknown");
                continue;
            }

            add(name, source->second.text);
            add(name, to_hex(m_impl->shaders.find(name)->second.interface_hash));
            for (const IncludeFile& include : source->second.includes) {
                add(get_file_name(include.path), include.text);
            }
        }

        return compute_text_hash(text);
    }

    std::string TemplateCompiler::compile(
        const std::string&               replaced_file,
        const std::string&               code,
        const std::vector<TemplatePass>& passes,
        std::string&                     out_library
    ) const {
        if (!m_impl->compiler_error.empty()) {
            return m_impl->compiler_error;
        }

        // Keep only the wanted variants.
        ShaderSet                         shaders;
        std::map<std::string, SourceFile> sources;
        for (const TemplatePass& wanted : passes) {
            const auto known = m_impl->shaders.find(wanted.shader);
            if (known == m_impl->shaders.end()) {
                return "unknown shader " + wanted.shader;
            }

            const auto [shader, is_new] = shaders.emplace(wanted.shader, known->second);
            if (is_new) {
                for (PassDecl& pass : shader->second.passes) {
                    pass.variants.assign(pass.variants.size(), false);
                }

                SourceFile& source = sources.emplace(wanted.shader, m_impl->sources.at(wanted.shader)).first->second;
                const auto  file =
                    std::find_if(source.includes.begin(), source.includes.end(), [&](const IncludeFile& include) {
                        return get_file_name(include.path) == replaced_file;
                    });
                if (file == source.includes.end()) {
                    return "the shader " + wanted.shader + " does not include " + replaced_file;
                }

                file->text = code;
            }

            auto&      all  = shader->second.passes;
            const auto pass = std::find_if(all.begin(), all.end(), [&](const PassDecl& candidate) {
                return candidate.name == wanted.pass;
            });
            if (pass == all.end() || wanted.option_index >= pass->variants.size()) {
                return "the shader " + wanted.shader + " has no such variant of the pass " + wanted.pass;
            }

            pass->variants[wanted.option_index] = true;
        }

        std::vector<Job> jobs = make_jobs(shaders, sources);
        run_jobs(jobs, m_impl->compiler, m_impl->options);
        return finish_jobs(shaders, jobs, out_library);
    }

} // namespace wmoge::shader_tools
