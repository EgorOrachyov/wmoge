# Declare a plugin library, linked by the applications that select it. Dependencies are private unless named public.
# Each entry of MODULES is a folder code/<domain>/<module> below the plugin root with its own include and src folders.
# PUBLIC_HEADERS, PRIVATE_SOURCES, SCHEMAS and RUNTIME_FILES are relative to the plugin root, which also contains
# <name>.wgplugin.
function(wmoge_add_plugin)
    cmake_parse_arguments(PARSE_ARGV 0 p "" "NAME;DOMAIN"
        "MODULES;PUBLIC_HEADERS;PRIVATE_SOURCES;MODULE_DEPS;PUBLIC_EXTERNAL_DEPS;PRIVATE_EXTERNAL_DEPS;PUBLIC_PLUGIN_DEPS;PRIVATE_PLUGIN_DEPS;SCHEMAS;RUNTIME_FILES")
    set(id wmoge_plugin_${p_NAME})
    if(p_UNPARSED_ARGUMENTS OR NOT p_NAME MATCHES "^[a-z][a-z0-9_]*$" OR NOT p_DOMAIN MATCHES "^(runtime|dev|editor)$"
       OR NOT p_MODULES OR NOT p_PRIVATE_SOURCES)
        message(FATAL_ERROR "Invalid plugin declaration '${p_NAME}': ${p_UNPARSED_ARGUMENTS}")
    elseif(TARGET ${id})
        message(FATAL_ERROR "Duplicate plugin: ${p_NAME}")
    elseif(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${p_NAME}.wgplugin")
        message(FATAL_ERROR "Missing plugin descriptor: ${CMAKE_CURRENT_SOURCE_DIR}/${p_NAME}.wgplugin")
    endif()

    if(WG_BUILD_SHARED)
        add_library(${id} SHARED ${p_PRIVATE_SOURCES})
        # The library has the same name on every platform and is found by it.
        set_target_properties(${id} PROPERTIES PREFIX ""
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins/${p_DOMAIN}"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins/${p_DOMAIN}")
    else()
        add_library(${id} STATIC ${p_PRIVATE_SOURCES})
    endif()
    add_library(wmoge::plugin::${p_NAME} ALIAS ${id})
    set_target_properties(${id} PROPERTIES WG_DOMAIN ${p_DOMAIN} WG_MODULES "${p_MODULES}" POSITION_INDEPENDENT_CODE ON)
    target_compile_features(${id} PUBLIC cxx_std_20)
    target_link_libraries(${id} PUBLIC wmoge::engine PRIVATE wmoge_compiler)

    # Each plugin exports through its own macro, such as WG_RHI_VULKAN_API.
    include(GenerateExportHeader)
    string(TOUPPER "${p_NAME}" upper)
    set(generated "${wmoge_BINARY_DIR}/generated/plugins/${p_NAME}")
    generate_export_header(${id}
        EXPORT_MACRO_NAME WG_${upper}_API
        EXPORT_FILE_NAME "${generated}/wmoge/${p_NAME}/export.hpp")
    target_include_directories(${id} PUBLIC "${generated}")

    # Schemas can import those of engine modules and public plugin dependencies.
    set(schema_deps ${p_MODULE_DEPS})
    foreach(dep IN LISTS p_PUBLIC_PLUGIN_DEPS)
        if(TARGET wmoge_plugin_${dep})
            get_target_property(modules wmoge_plugin_${dep} WG_MODULES)
            list(APPEND schema_deps ${modules})
        endif()
    endforeach()

    set(bases "")
    foreach(module IN LISTS p_MODULES)
        set(base "${CMAKE_CURRENT_SOURCE_DIR}/code/${p_DOMAIN}/${module}")
        if(NOT IS_DIRECTORY "${base}")
            message(FATAL_ERROR "${p_NAME}: missing module folder ${base}")
        endif()
        target_include_directories(${id} PRIVATE "${base}/src")
        if(IS_DIRECTORY "${base}/include")
            list(APPEND bases "${base}/include")
        endif()
        set(schemas ${p_SCHEMAS})
        list(FILTER schemas INCLUDE REGEX "^code/${p_DOMAIN}/${module}/schemas/.+\\.wgschema$")
        if(schemas)
            list(REMOVE_ITEM p_SCHEMAS ${schemas})
            list(TRANSFORM schemas REPLACE "^code/${p_DOMAIN}/${module}/" "")
            wmoge_schema_inputs(${module} "${base}" ${schemas} DEPS ${schema_deps}
                EXPORT "WG_${upper}_API=wmoge/${p_NAME}/export.hpp")
            target_include_directories(${id} PUBLIC "${base}/generated/include")
            target_sources(${id} PRIVATE "${base}/generated/src/registration.generated.cpp")
            foreach(schema IN LISTS schemas)
                string(REGEX REPLACE "^schemas/(.+)\\.wgschema$" "generated/src/\\1.generated.cpp" source "${schema}")
                target_sources(${id} PRIVATE "${base}/${source}")
            endforeach()
        endif()
    endforeach()
    if(p_SCHEMAS)
        message(FATAL_ERROR "${p_NAME}: expected .wgschema files under code/${p_DOMAIN}/<module>/schemas/: ${p_SCHEMAS}")
    endif()
    if(p_PUBLIC_HEADERS)
        target_sources(${id} PUBLIC FILE_SET HEADERS BASE_DIRS ${bases} FILES ${p_PUBLIC_HEADERS})
    endif()

    foreach(dep IN LISTS p_MODULE_DEPS)
        if(NOT TARGET wmoge_module_${dep})
            message(FATAL_ERROR "${p_NAME} -> ${dep}: missing engine module")
        endif()
        get_target_property(domain wmoge_module_${dep} WG_DOMAIN)
        _wmoge_check_plugin_domain(${p_NAME} ${p_DOMAIN} ${dep} ${domain})
    endforeach()
    foreach(scope PUBLIC PRIVATE)
        foreach(dep IN LISTS p_${scope}_EXTERNAL_DEPS)
            if(NOT TARGET wmoge::deps::${dep})
                message(FATAL_ERROR "${p_NAME} -> ${dep}: missing dependency adapter")
            endif()
            target_link_libraries(${id} ${scope} wmoge::deps::${dep})
        endforeach()
        # Plugins are added in dependency order, which also excludes cycles.
        foreach(dep IN LISTS p_${scope}_PLUGIN_DEPS)
            if(NOT TARGET wmoge_plugin_${dep})
                message(FATAL_ERROR "${p_NAME} -> ${dep}: missing plugin, or added later")
            endif()
            get_target_property(domain wmoge_plugin_${dep} WG_DOMAIN)
            _wmoge_check_plugin_domain(${p_NAME} ${p_DOMAIN} ${dep} ${domain})
            target_link_libraries(${id} ${scope} wmoge_plugin_${dep})
        endforeach()
    endforeach()
    if(p_RUNTIME_FILES)
        wmoge_stage_runtime_files(${p_NAME} "plugins/${p_DOMAIN}/${p_NAME}" ${p_RUNTIME_FILES})
    endif()
    set(plugin_deps ${p_PUBLIC_PLUGIN_DEPS} ${p_PRIVATE_PLUGIN_DEPS})
    set_target_properties(${id} PROPERTIES WG_PLUGIN_DEPS "${plugin_deps}")
    _wmoge_check_plugin(${p_NAME} ${p_DOMAIN} "${p_MODULES}" "${plugin_deps}")
endfunction()

# Compare the declaration with <name>.wgplugin and stage the file beside the library.
function(_wmoge_check_plugin name domain modules deps)
    if(NOT TARGET wmoge_exe_plugin_checker)
        return()
    endif()
    set(input "${CMAKE_CURRENT_SOURCE_DIR}/${name}.wgplugin")
    set(output "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins/${domain}/${name}.wgplugin")
    add_custom_command(OUTPUT "${output}"
        COMMAND wmoge_exe_plugin_checker "${input}" ${name} ${domain} --modules ${modules} --dependencies ${deps}
        COMMAND ${CMAKE_COMMAND} -E copy "${input}" "${output}"
        DEPENDS wmoge_exe_plugin_checker "${input}" "${CMAKE_CURRENT_LIST_FILE}"
        VERBATIM)
    add_custom_target(wmoge_check_plugin_${name} ALL DEPENDS "${output}")
    # Shipping has no checker. Only single-config builds can therefore let the plugin itself fail.
    if(_multi)
        _wmoge_exclude_from_shipping(wmoge_check_plugin_${name})
    else()
        add_dependencies(wmoge_plugin_${name} wmoge_check_plugin_${name})
    endif()
endfunction()

# Select plugins for an executable and generate its wmoge::plugin::get_plugin_table(), which includes all transitive
# dependencies. Static builds link the plugins. Shared builds only build them, because the executable loads them.
function(wmoge_select_plugins target)
    set(pending ${ARGN})
    set(plugins "")
    set(entries "")
    set(table "")
    while(pending)
        list(POP_FRONT pending name)
        set(id wmoge_plugin_${name})
        if(NOT TARGET ${id})
            message(FATAL_ERROR "${target} -> ${name}: missing plugin, or added later")
        elseif(name IN_LIST plugins)
            continue()
        endif()
        list(APPEND plugins ${name})
        get_target_property(deps ${id} WG_PLUGIN_DEPS)
        list(APPEND pending ${deps})
        set(entry nullptr)
        set(path "")
        if(WG_BUILD_SHARED)
            get_target_property(domain ${id} WG_DOMAIN)
            add_dependencies(${target} ${id})
            set(path "plugins/${domain}/$<TARGET_FILE_NAME:${id}>")
        else()
            target_link_libraries(${target} PRIVATE ${id})
            set(entry "&wmoge_plugin_${name}")
            string(APPEND entries "extern \"C\" const wmoge::plugin::PluginDesc* wmoge_plugin_${name}() noexcept;\n")
        endif()
        set(dependencies "{}")
        if(deps)
            list(JOIN deps "\", \"" names)
            string(APPEND entries "static constexpr wmoge::StringView DEPENDENCIES_${name}[] = {\"${names}\"};\n")
            set(dependencies "DEPENDENCIES_${name}")
        endif()
        string(APPEND table "    {.name = \"${name}\", .entry = ${entry}, .path = \"${path}\", .dependencies = ${dependencies}},\n")
    endwhile()
    if(NOT plugins)
        message(FATAL_ERROR "${target}: no plugins selected")
    endif()

    set(output "${WG_GENERATED}/plugins/${target}.generated.cpp")
    file(GENERATE OUTPUT "${output}" CONTENT "// Generated by wmoge_select_plugins.
#include <wmoge/plugin/plugin_manager.hpp>

${entries}
static constexpr wmoge::plugin::AvailablePlugin PLUGINS[] = {
${table}};

wmoge::Span<const wmoge::plugin::AvailablePlugin> wmoge::plugin::get_plugin_table() noexcept {
    return PLUGINS;
}
")
    target_sources(${target} PRIVATE "${output}")
endfunction()

# Link plugins into an executable that uses their public interface without loading them. Windows finds libraries only
# beside the executable.
function(wmoge_link_plugins target)
    foreach(name IN LISTS ARGN)
        target_link_libraries(${target} PRIVATE wmoge::plugin::${name})
        if(WG_BUILD_SHARED AND WIN32)
            # A plugin can change without its import library, so link again to refresh the copy.
            set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:wmoge_plugin_${name}>")
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:wmoge_plugin_${name}>"
                    "$<TARGET_FILE_DIR:${target}>"
                VERBATIM)
        endif()
    endforeach()
endfunction()

function(_wmoge_check_plugin_domain name domain dep dest)
    if((domain STREQUAL "runtime" AND NOT dest STREQUAL "runtime") OR (domain STREQUAL "dev" AND dest STREQUAL "editor"))
        message(FATAL_ERROR "${name} -> ${dep}: forbidden domain edge ${domain} -> ${dest}")
    endif()
endfunction()
