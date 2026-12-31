# Declare a project with <name>.wgame. The explicit target wmoge_projects cooks it for Shipping to projects/<name>/
# beside the executables and copies its settings. Shipping builds need the cooker from WG_HOST_TOOLS_DIR.
function(wmoge_add_project name directory)
    if(WG_HOST_TOOLS_DIR)
        find_program(project_cooker wmoge_project_cooker PATHS "${WG_HOST_TOOLS_DIR}"
            NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH NO_CACHE REQUIRED)
    elseif(CMAKE_CROSSCOMPILING OR CMAKE_BUILD_TYPE STREQUAL "Shipping")
        return()
    else()
        set(project_cooker wmoge_exe_project_cooker)
    endif()

    cmake_path(ABSOLUTE_PATH directory)
    set(output "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/projects/${name}")
    if(NOT TARGET wmoge_projects)
        add_custom_target(wmoge_projects)
    endif()
    add_custom_target(wmoge_projects_${name}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${output}/config"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${directory}/config" "${output}/config"
        COMMAND ${project_cooker} "${directory}/${name}.wgame" "${output}/project.wgcooked"
            --runtime "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" "${output}/runtime.wgcooked"
        DEPENDS ${project_cooker}
        VERBATIM)
    add_dependencies(wmoge_projects_${name} wmoge_runtime_files)
    add_dependencies(wmoge_projects wmoge_projects_${name})
endfunction()

# Copy YAML files of the runtime, which are relative to the current directory, below a folder beside the executables.
function(wmoge_stage_runtime_files name folder)
    set(outputs "")
    foreach(file IN LISTS ARGN)
        set(output "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${folder}/${file}")
        add_custom_command(OUTPUT "${output}"
            COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/${file}" "${output}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${file}"
            VERBATIM)
        list(APPEND outputs "${output}")
    endforeach()
    if(NOT TARGET wmoge_runtime_files)
        add_custom_target(wmoge_runtime_files ALL)
    endif()
    add_custom_target(wmoge_runtime_files_${name} ALL DEPENDS ${outputs})
    add_dependencies(wmoge_runtime_files wmoge_runtime_files_${name})
endfunction()
