/**********************************************************************************/
/* Wmoge game engine                                                              */
/* Available at github https://github.com/EgorOrachyov/wmoge                      */
/**********************************************************************************/
/* MIT License                                                                    */
/*                                                                                */
/* Copyright (c) 2023 Egor Orachyov                                               */
/*                                                                                */
/* Permission is hereby granted, free of charge, to any person obtaining a copy   */
/* of this software and associated documentation files (the "Software"), to deal  */
/* in the Software without restriction, including without limitation the rights   */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell      */
/* copies of the Software, and to permit persons to whom the Software is          */
/* furnished to do so, subject to the following conditions:                       */
/*                                                                                */
/* The above copyright notice and this permission notice shall be included in all */
/* copies or substantial portions of the Software.                                */
/*                                                                                */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR     */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,       */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE    */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER         */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,  */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE  */
/* SOFTWARE.                                                                      */
/**********************************************************************************/

#include "shader_manager.hpp"

#include "core/ioc_container.hpp"
#include "core/log.hpp"
#include "core/string_utils.hpp"
#include "core/task.hpp"
#include "io/cfg_val_manager.hpp"
#include "io/enum.hpp"
#include "math/math_utils.hpp"
#include "platform/file_system.hpp"
#include "profiler/profiler_cpu.hpp"
#include "profiler/profiler_gpu.hpp"
#include "render/pso/pso_cache.hpp"
#include "render/shader/shader_builder.hpp"
#include "render/shader/shader_compiler.hpp"
#include "render/shader/shader_library.hpp"
#include "render/shader/shader_manager.hpp"
#include "render/texture/texture_manager.hpp"
#include "rtti/type_storage.hpp"

#include <cassert>
#include <functional>
#include <mutex>
#include <shared_mutex>
#include <sstream>

namespace wmoge {

    ShaderManager::ShaderManager(TaskManager*    task_manager,
                                 FileSystem*     file_system,
                                 GfxDriver*      gfx_driver,
                                 TextureManager* texture_manager,
                                 ShaderLibrary*  shader_library,
                                 PsoCache*       pso_cache,
                                 CfgValManager*  cfg_manager) {
        WG_PROFILE_CPU_GRC("ShaderManager::ShaderManager");

        m_task_manager    = task_manager;
        m_file_system     = file_system;
        m_gfx_driver      = gfx_driver;
        m_texture_manager = texture_manager;
        m_shader_library  = shader_library;
        m_pso_cache       = pso_cache;

        WG_CFG_BIND_VAL(cfg_manager, m_shaders_folder, "folder where shader sources are located");
        WG_CFG_BIND_VAL(cfg_manager, m_shaders_cache_path, "folder to cache compiled shaders");
        WG_CFG_BIND_VAL(cfg_manager, m_compilation_enable, "enables shaders compilation at runtime");
        WG_CFG_BIND_VAL(cfg_manager, m_load_cache, "allows to load compiled shaders from cache");
        WG_CFG_BIND_VAL(cfg_manager, m_save_cache, "allows to save compiled shaders to disk");
        WG_CFG_BIND_VAL(cfg_manager, m_hot_reload_enable, "allows hot reload at runtime of shaders");
        WG_CFG_BIND_VAL(cfg_manager, m_hot_reload_on_change, "allows reload on shader changes");
        WG_CFG_BIND_VAL(cfg_manager, m_hot_reload_on_trigger, "allows reload by manual trigger");
        WG_CFG_BIND_VAL(cfg_manager, m_hot_reload_interval_sec, "minimum interval for reloads");

        m_active_platform = m_gfx_driver->get_shader_platform();
        m_callback        = std::make_shared<Shader::Callback>([this](Shader* shader) { remove_shader(shader); });

        auto builtin_types = ShaderTypes::builtin();
        for (auto& type : builtin_types) {
            add_global_type(type);
        }

        m_compiler_options = ShaderCompilerOptions();// debug options
        m_compiler_env.path_includes.insert(m_shaders_folder);
    }

    Status ShaderManager::load_shader_reflection(const ShaderFile& file, ShaderReflection& reflection) {
        WG_PROFILE_CPU_GRC("ShaderManager::load_shader");

        ShaderBuilder builder;

        builder.set_name(file.name);
        builder.set_domain(file.domain);
        builder.add_ui_info(file.ui_name.empty() ? file.name.str() : file.ui_name, file.ui_hint);

        for (const auto& source : file.sources) {
            builder.add_source(SID(source.file), source.module, source.lang);
        }

        std::int16_t next_pad_idx   = 0;
        std::int16_t next_block_idx = 0;

        buffered_vector<std::int16_t> inline_params_idx;
        buffered_vector<Strid>        inline_params_names;
        buffered_vector<std::int16_t> inline_params_sizes;

        std::function<void(const Ref<ShaderType>&)> register_type_func;

        auto register_type = [&](const Ref<ShaderType>& type) {
            if (type->type == ShaderBaseType::Struct) {
                for (const auto& field : type->fields) {
                    auto field_type = find_global_type(field.type).value();
                    register_type_func(field_type);
                }
            }
            builder.add_type(type);
        };

        register_type_func = register_type;

        for (const auto& param_block : file.param_blocks) {
            bool         block_has_inline_params = false;
            std::int16_t block_size              = 0;

            for (const auto& param : param_block.params) {
                auto qtype = find_global_type(param.type);

                if (!qtype) {
                    WG_LOG_ERROR("failed to find param type " << param.type);
                    return StatusCode::InvalidData;
                }

                auto type = qtype.value();
                register_type_func(type);

                if (type->is_primitive) {
                    block_has_inline_params = true;

                    assert(param.elements == 1);
                    block_size += std::int16_t(Math::align(type->byte_size, sizeof(Vec4f)));
                }
            }

            inline_params_idx.push_back(block_has_inline_params ? next_block_idx : -1);
            inline_params_names.push_back(block_has_inline_params ? SID("InlineParamBlock" + StringUtils::from_int(next_block_idx)) : Strid());
            inline_params_sizes.push_back(block_size);
            next_block_idx++;
        }

        for (std::int16_t i = 0; i < std::int16_t(file.param_blocks.size()); i++) {
            const auto& param_block = file.param_blocks[i];

            if (inline_params_idx[i] == -1) {
                continue;
            }

            auto struct_bilder = builder.add_struct(inline_params_names[i], inline_params_sizes[i]);

            for (const auto& param : param_block.params) {
                auto type = find_global_type(param.type).value();
                if (!type->is_primitive) {
                    continue;
                }

                std::size_t field_size         = type->byte_size;
                std::size_t field_size_aligned = Math::align(type->byte_size, sizeof(Vec4f));

                struct_bilder.add_field(param.name, type->name, param.value);

                while (field_size < field_size_aligned) {
                    auto filler_type = ShaderTypes::FLOAT;
                    builder.add_type(filler_type);
                    struct_bilder.add_field(SID("Padding" + StringUtils::from_int(next_pad_idx++)), filler_type->name);
                    field_size += filler_type->byte_size;
                }
            }

            struct_bilder.end_struct();
        }

        for (std::int16_t i = 0; i < std::int16_t(file.param_blocks.size()); i++) {
            const auto& param_block      = file.param_blocks[i];
            const bool  has_inline_block = inline_params_idx[i] != -1;

            auto space_builder = builder.add_space(param_block.name, param_block.type);

            if (has_inline_block) {
                space_builder.add_inline_uniform_buffer(inline_params_names[i], inline_params_names[i]);
            }

            for (const auto& param : param_block.params) {
                auto type = find_global_type(param.type).value();
                if (type->is_primitive) {
                    continue;
                }

                if (param.binding == ShaderBindingType::UniformBuffer) {
                    space_builder.add_uniform_buffer(param.name, param.type);
                    continue;
                }
                if (param.binding == ShaderBindingType::StorageBuffer) {
                    space_builder.add_storage_buffer(param.name, param.type);
                    continue;
                }
                if (type == ShaderTypes::SAMPLER2D) {
                    auto texture = Enum::parse<DefaultTexture>((std::string) param.value);
                    auto sampler = DefaultSampler::Default;
                    space_builder.add_texture_2d(param.name, texture, sampler);
                    continue;
                }
                if (type == ShaderTypes::SAMPLER2D_ARRAY) {
                    space_builder.add_texture_2d_array(param.name, {}, {});
                    continue;
                }
                if (type == ShaderTypes::SAMPLER_CUBE) {
                    space_builder.add_texture_cube(param.name, {}, {});
                    continue;
                }
                if (type == ShaderTypes::IMAGE2D) {
                    space_builder.add_storage_image_2d(param.name, param.qualifiers);
                    continue;
                }

                WG_LOG_ERROR("unsupported type for shader script " << param.type);
                return StatusCode::InvalidData;
            }

            space_builder.end_space();
        }

        for (const auto& techique : file.techniques) {
            auto technique_builder = builder.add_technique(techique.name);

            technique_builder.add_ui_info(techique.ui_name.empty() ? techique.name.str() : techique.ui_name, techique.ui_hint);

            for (const auto& tag : techique.tags) {
                technique_builder.add_tag(tag.first, tag.second);
            }

            for (const auto& pass : techique.passes) {
                auto pass_builder = technique_builder.add_pass(pass.name);

                pass_builder.add_ui_info(pass.ui_name.empty() ? pass.name.str() : pass.ui_name, pass.ui_hint);

                for (const auto& option : techique.options) {
                    pass_builder.add_option(option.name, option.variants);
                }
                for (const auto& option : pass.options) {
                    pass_builder.add_option(option.name, option.variants);
                }

                for (const auto& tag : pass.tags) {
                    pass_builder.add_tag(tag.first, tag.second);
                }

                pass_builder.add_state(pass.state);
                pass_builder.end_pass();
            }

            technique_builder.end_technique();
        }

        WG_CHECKED(builder.finish());

        reflection = std::move(builder.get_reflection());

        for (const auto& param_block : file.param_blocks) {
            for (const auto& param : param_block.params) {
                ShaderParamInfo& param_info = reflection.params_info[reflection.params_id[param.name]];
                param_info.ui_name          = param.ui_name.empty() ? param.name.str() : param.ui_name;
                param_info.ui_hint          = param.ui_hint;
            }
        }

        return WG_OK;
    }

    Status ShaderManager::build_types_map(ShaderReflection& reflection) {
        assert(reflection.type_map.empty());

        reflection.type_map.resize(reflection.type_idxs.size());

        for (const ShaderTypeIdx& type_idx : reflection.type_idxs) {
            auto gtype = find_global_type(type_idx);
            if (gtype) {
                reflection.type_map[type_idx.idx] = *gtype;
                continue;
            }
            auto dtype = reflection.declarations.find(type_idx.name);
            if (dtype != reflection.declarations.end()) {
                reflection.type_map[type_idx.idx] = dtype->second;
                continue;
            }
            WG_LOG_ERROR("no type to build type map for "
                         << reflection.shader_name
                         << " type idx " << type_idx.name
                         << " idx=" << type_idx.idx);

            return StatusCode::InvalidData;
        }

        return WG_OK;
    }

    void ShaderManager::add_shader(const Ref<Shader>& shader) {
        assert(!has_shader(shader.get()));

        shader->set_shader_callback(m_callback);

        auto& entry = add_entry(shader);
        {
            std::unique_lock lock(entry.mutex);

            for (std::int16_t space_idx = 0; space_idx < shader->get_num_spaces(); space_idx++) {
                GfxDescSetLayoutDesc layout_desc;
                shader->fill_layout_desc(layout_desc, space_idx);
                Ref<GfxDescSetLayout> layout = m_pso_cache->get_or_create_desc_layout(layout_desc);
                entry.layouts.push_back(std::move(layout));
            }

            entry.pso_layout = m_pso_cache->get_or_create_pso_layout(entry.layouts);
        }

        if (m_load_cache) {
            load_cache(shader.get(), m_active_platform, true);
        }
    }

    void ShaderManager::remove_shader(Shader* shader) {
        assert(has_shader(shader));

        if (m_save_cache) {
            save_cache(shader, m_active_platform);
        }

        remove_entry(shader);
    }

    bool ShaderManager::has_shader(Shader* shader) {
        return get_entry(shader) != nullptr;
    }

    const GfxDescSetLayoutRef& ShaderManager::get_shader_layout(Shader* shader, std::int16_t space) {
        auto& entry = get_entry_ref(shader);
        return entry.layouts[space];
    }

    const GfxPsoLayoutRef& ShaderManager::get_shader_pso_layout(Shader* shader) {
        auto& entry = get_entry_ref(shader);
        return entry.pso_layout;
    }

    std::optional<Ref<GfxShaderProgram>> ShaderManager::try_get_or_create_program(Shader* shader, GfxShaderPlatform platform, const ShaderPermutation& permutation, bool wait_compiled) {
        WG_PROFILE_CPU_GRC("ShaderManager::try_get_or_create_program");

        Ref<GfxShaderProgram> fast_lookup = find_program(shader, platform, permutation);
        if (fast_lookup) {
            return fast_lookup;
        }

        auto&            shader_entry = get_entry_ref(shader);
        std::unique_lock lock(shader_entry.mutex);

        ShaderProgram& entry = shader_entry.cache.get_or_add_entry(platform, permutation);

        if (entry.status == ShaderStatus::InCompilation) {
            return std::nullopt;
        }
        if (entry.status == ShaderStatus::Failed) {
            return std::nullopt;
        }
        if (entry.status == ShaderStatus::Compiled) {
            return entry.program;
        }
        if (entry.status == ShaderStatus::InBytecode) {
            const ShaderReflection& reflection = shader->get_reflection();

            GfxShaderProgramHeader program_header;
            for (std::size_t i = 0; i < reflection.sources.size(); i++) {
                GfxShaderHeader& header = program_header.emplace_back();
                header.module_type      = reflection.sources[i].module;
                header.shader_hash      = entry.modules[i];
            }

            entry.program = m_pso_cache->get_or_create_program(program_header, entry.name);
            if (entry.program) {
                entry.status = ShaderStatus::Compiled;
                WG_LOG_INFO("create from cache " << entry.name);
                return entry.program;
            }

            entry.status = ShaderStatus::None;
            entry.modules.clear();
        }
        if (entry.status == ShaderStatus::None) {
            if (!is_compilation_enabled()) {
                entry.status = ShaderStatus::Failed;
                WG_LOG_INFO("failed to create " << entry.name << ", compilation disabled");
                return std::nullopt;
            }

            Ref<ShaderCompilerRequest> request;

            Async compilation_task = compile_program(shader, platform, permutation, request);
            if (compilation_task.is_completed() && compilation_task.is_failed()) {
                entry.status = ShaderStatus::Failed;
                return std::nullopt;
            }

            Task cache_task(request->input.name, [shader_library = m_shader_library, permutation, platform, request, weak_shader_entry = WeakRef<Entry>(&shader_entry)](TaskContext&) -> Status {
                WG_PROFILE_CPU_GRC("Shader::cache_compiled_program");

                Ref<Entry> shader_entry = weak_shader_entry.acquire();
                if (!shader_entry) {
                    return WG_OK;
                }

                std::unique_lock lock(shader_entry->mutex);
                ShaderProgram&   entry = shader_entry->cache.get_or_add_entry(platform, permutation);

                if (!request->output.status) {
                    return StatusCode::Error;
                }

                std::size_t num_modules = request->output.bytecode.size();

                for (std::size_t i = 0; i < num_modules; i++) {
                    ShaderModule module;
                    module.name          = request->input.files[i].name;
                    module.module_type   = request->input.files[i].module_type;
                    module.bytecode      = request->output.bytecode[i];
                    module.bytecode_hash = request->output.bytecode_hashes[i];
                    module.source_hash   = request->output.source_hashes[i];

                    shader_library->fit_module(platform, module);
                    entry.modules.push_back(module.bytecode_hash);
                }

                return WG_OK;
            });

            auto cache_task_hnd = cache_task.schedule(m_task_manager, compilation_task);

            cache_task_hnd.add_on_completion([platform, permutation, weak_shader_entry = WeakRef<Entry>(&shader_entry)](AsyncStatus status, std::optional<int>&) {
                Ref<Entry> shader_entry = weak_shader_entry.acquire();
                if (!shader_entry) {
                    return;
                }

                std::unique_lock lock(shader_entry->mutex);
                ShaderProgram&   entry = shader_entry->cache.get_or_add_entry(platform, permutation);

                entry.compilation_task.reset();
                entry.status = status == AsyncStatus::Ok ? ShaderStatus::InBytecode : ShaderStatus::Failed;

                WG_LOG_INFO("finish compilation of entry " << entry.name << " status=" << Enum::to_str(entry.status));
                return;
            });

            entry.status           = ShaderStatus::InCompilation;
            entry.permutation      = permutation;
            entry.name             = request->input.name;
            entry.compilation_task = cache_task_hnd.as_async();
        }

        return std::nullopt;
    }

    Ref<GfxShaderProgram> ShaderManager::get_or_create_program(Shader* shader, GfxShaderPlatform platform, const ShaderPermutation& permutation) {
        WG_PROFILE_CPU_GRC("ShaderManager::get_or_create_program");

        std::optional<Ref<GfxShaderProgram>> fast_lookup = try_get_or_create_program(shader, platform, permutation);
        if (fast_lookup) {
            return *fast_lookup;
        }

        Async compilation_task;

        auto& entry = get_entry_ref(shader);
        {
            std::shared_lock lock(entry.mutex);
            auto             query = entry.cache.find_program(platform, permutation);
            assert(query);

            compilation_task = (*query)->compilation_task;
        }

        if (compilation_task.is_not_null()) {
            compilation_task.wait_completed();
        }

        return try_get_or_create_program(shader, platform, permutation).value_or(nullptr);
    }

    Ref<GfxShaderProgram> ShaderManager::find_program(Shader* shader, GfxShaderPlatform platform, const ShaderPermutation& permutation) {
        auto&            entry = get_entry_ref(shader);
        std::shared_lock lock(entry.mutex);

        auto query = entry.cache.find_program(platform, permutation);
        if (!query) {
            return Ref<GfxShaderProgram>();
        }

        return query.value()->program;
    }

    std::optional<ShaderStatus> ShaderManager::find_program_status(Shader* shader, GfxShaderPlatform platform, const ShaderPermutation& permutation) {
        auto&            entry = get_entry_ref(shader);
        std::shared_lock lock(entry.mutex);

        auto query = entry.cache.find_program(platform, permutation);
        if (!query) {
            return std::nullopt;
        }

        return query.value()->status;
    }

    Async ShaderManager::precache_program(Shader* shader, GfxShaderPlatform platform, const ShaderPermutation& permutation) {
        WG_PROFILE_CPU_GRC("ShaderManager::precache_program");

        return Async();
    }

    Async ShaderManager::compile_program(Shader* shader, GfxShaderPlatform platform, const ShaderPermutation& permutation, Ref<ShaderCompilerRequest>& request, Async depends_on) {
        WG_PROFILE_CPU_GRC("ShaderManager::compile_program");

        Async result = Async::failed();

        if (platform == GfxShaderPlatform::None || platform == GfxShaderPlatform::Max) {
            WG_LOG_ERROR("cannot compile program for platfrom " << Enum::to_str(platform));
            return result;
        }

        ShaderCompiler* shader_compiler = find_compiler(platform);
        if (!shader_compiler) {
            WG_LOG_ERROR("no compiler found for platfrom " << Enum::to_str(platform));
            return result;
        }

        request                = make_ref<ShaderCompilerRequest>();
        request->input.env     = m_compiler_env;
        request->input.options = m_compiler_options;

        if (!shader->fill_compiler_input(shader_compiler->get_lang(), platform, permutation, shader_compiler, request->input)) {
            WG_LOG_ERROR("failed to get compiler input for " << request->input.name);
            return result;
        }

        return shader_compiler->compile(request, depends_on);
    }

    Status ShaderManager::load_cache(Shader* shader, GfxShaderPlatform platform, bool allow_missing) {
        WG_PROFILE_CPU_GRC("ShaderManager::load_cache");

        auto&            entry = get_entry_ref(shader);
        std::unique_lock lock(entry.mutex);

        const std::string path = entry.cache.make_cache_file_name(m_shaders_cache_path, shader->get_shader_name().str(), platform);
        return entry.cache.load_cache(m_file_system, path, platform, allow_missing);
    }

    Status ShaderManager::save_cache(Shader* shader, GfxShaderPlatform platform) {
        WG_PROFILE_CPU_GRC("ShaderManager::save_cache");

        auto&            entry = get_entry_ref(shader);
        std::unique_lock lock(entry.mutex);

        const std::string path = entry.cache.make_cache_file_name(m_shaders_cache_path, shader->get_shader_name().str(), platform);
        return entry.cache.save_cache(m_file_system, path, platform);
    }

    std::optional<ShaderTypeIdx> ShaderManager::find_global_type_idx(Strid name) {
        auto q = m_global_types.find(name);
        if (q != m_global_types.end()) {
            return ShaderTypeIdx{q->second->name, -1};
        }
        return std::nullopt;
    }

    std::optional<Ref<ShaderType>> ShaderManager::find_global_type(Strid name) {
        auto q = m_global_types.find(name);
        if (q != m_global_types.end()) {
            return q->second;
        }
        return std::nullopt;
    }

    std::optional<Ref<ShaderType>> ShaderManager::find_global_type(ShaderTypeIdx idx) {
        return find_global_type(idx.name);
    }

    bool ShaderManager::is_global_type(Strid name) {
        auto q = m_global_types.find(name);
        return q != m_global_types.end();
    }

    ShaderCompiler* ShaderManager::find_compiler(GfxShaderPlatform platform) {
        assert(int(platform) < GfxLimits::NUM_PLATFORMS);
        return m_compilers[int(platform)].get();
    }

    void ShaderManager::add_compiler(Ref<ShaderCompiler> compiler) {
        assert(compiler);
        assert(int(compiler->get_platform()) < GfxLimits::NUM_PLATFORMS);
        assert(!m_compilers[int(compiler->get_platform())]);
        m_compilers[int(compiler->get_platform())] = std::move(compiler);
    }

    void ShaderManager::add_global_type(const Ref<ShaderType>& type) {
        m_global_types[type->name] = type;
    }

    void ShaderManager::validate_param_blocks(array_view<ShaderParamBlock*> param_blocks, const GfxCmdListRef& cmd_list) {
        if (param_blocks.empty()) {
            return;
        }

        WG_PROFILE_CPU_GRC("ShaderManager::validate_param_blocks");
        WG_PROFILE_GPU_SCOPE("ShaderManager::validate_param_blocks", cmd_list);

        buffered_vector<GfxBuffer*> buffers_for_barrier;

        for (ShaderParamBlock* block : param_blocks) {
            block->validate_buffers(m_gfx_driver, cmd_list, buffers_for_barrier);
            block->validate_set(m_gfx_driver, get_shader_layout(block->get_shader(), block->get_space()));
        }

        cmd_list->barrier_buffers(buffers_for_barrier);
    }

    GfxPsoGraphicsRef ShaderManager::get_or_create_pso_graphics(Shader* shader, const ShaderPermutation& permutation, const GfxRenderPassRef& render_pass, const GfxVertElements& vert_elements) {
        auto program = get_or_create_program(shader, get_active_platform(), permutation);
        if (!program) {
            return GfxPsoGraphicsRef();
        }
        GfxPsoStateGraphics state;
        state.pass        = render_pass;
        state.program     = program;
        state.layout      = get_shader_pso_layout(shader);
        state.vert_format = m_pso_cache->get_or_create_vert_format(vert_elements, vert_elements.to_name());
        shader->get_reflection().techniques[permutation.technique_idx].passes[permutation.pass_idx].state.fill(state);
        return m_pso_cache->get_or_create_pso(state, program->name());
    }

    GfxPsoComputeRef ShaderManager::get_or_create_pso_compute(Shader* shader, const ShaderPermutation& permutation) {
        auto program = get_or_create_program(shader, get_active_platform(), permutation);
        if (!program) {
            return GfxPsoComputeRef();
        }
        GfxPsoStateCompute state;
        state.program = program;
        state.layout  = get_shader_pso_layout(shader);
        return m_pso_cache->get_or_create_pso(state, program->name());
    }

    ShaderManager::Entry* ShaderManager::get_entry(Shader* shader) {
        std::shared_lock lock(m_mutex);

        auto query = m_shaders.find(shader);
        return query != m_shaders.end() ? query->second.get() : nullptr;
    }

    ShaderManager::Entry& ShaderManager::get_entry_ref(Shader* shader) {
        return *get_entry(shader);
    }

    ShaderManager::Entry& ShaderManager::add_entry(const Ref<Shader>& shader) {
        std::unique_lock lock(m_mutex);

        assert(shader);

        auto& entry     = m_shaders[shader.get()];
        entry           = make_ref<Entry>();
        entry->weak_ref = shader;

        return *entry;
    }

    void ShaderManager::remove_entry(Shader* shader) {
        std::unique_lock lock(m_mutex);

        m_shaders.erase(shader);
    }

}// namespace wmoge