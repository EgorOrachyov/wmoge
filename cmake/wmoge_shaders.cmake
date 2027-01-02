# Declare one shader library. Generation joins wmoge_generate and wmoge_check_generated. The explicit target
# wmoge_shaders compiles the library to shaders/<name>.wgshaders beside the executables and needs the Vulkan SDK.
# INCLUDES lists more folders with HLSL files.
function(wmoge_add_shaders name)
    cmake_parse_arguments(PARSE_ARGV 1 s "" "DIRECTORY" "DECLARATIONS;INCLUDES")
    if(s_UNPARSED_ARGUMENTS OR NOT s_DIRECTORY OR NOT s_DECLARATIONS)
        message(FATAL_ERROR "Invalid shader library '${name}': ${s_UNPARSED_ARGUMENTS}")
    endif()
    if(WG_HOST_TOOLS_DIR)
        find_program(shader_compiler wmoge_shader_compiler PATHS "${WG_HOST_TOOLS_DIR}"
            NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH NO_CACHE REQUIRED)
    elseif(CMAKE_CROSSCOMPILING OR CMAKE_BUILD_TYPE STREQUAL "Shipping")
        return()
    else()
        set(shader_compiler wmoge_exe_shader_compiler)
    endif()

    cmake_path(ABSOLUTE_PATH s_DIRECTORY)
    _wmoge_add_generation(shaders_${name} ${shader_compiler} "${s_DIRECTORY}"
        generate ${name} generated ${s_DECLARATIONS})

    set(output "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/${name}.wgshaders")
    set(includes "")
    foreach(folder IN LISTS s_INCLUDES)
        cmake_path(ABSOLUTE_PATH folder)
        list(APPEND includes --include "${folder}")
    endforeach()
    set(dxc "")
    if(WG_DXC_PATH)
        set(dxc --dxc "${WG_DXC_PATH}")
    endif()
    if(NOT TARGET wmoge_shaders)
        add_custom_target(wmoge_shaders)
    endif()
    add_custom_target(wmoge_shaders_${name}
        COMMAND ${shader_compiler} build ${name} generated ${s_DECLARATIONS}
            --output "${output}"
            --cache "${wmoge_SOURCE_DIR}/.wmoge/cache/shaders"
            --include "${wmoge_SOURCE_DIR}/engine/shaders" ${includes}
            ${dxc} "$<$<CONFIG:Shipping>:--strip>"
        WORKING_DIRECTORY "${s_DIRECTORY}"
        DEPENDS ${shader_compiler}
        COMMAND_EXPAND_LISTS VERBATIM)
    add_dependencies(wmoge_shaders wmoge_shaders_${name})
endfunction()
