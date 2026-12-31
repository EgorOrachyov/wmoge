# Only Shipping works without the project loader, which cross-compiled builds and builds with prebuilt tools lack.
if(NOT TARGET wmoge::project AND NOT CMAKE_BUILD_TYPE STREQUAL "Shipping")
    return()
endif()

add_subdirectory(plugins/sample_mixer)

wmoge_schema_inputs(options "${CMAKE_CURRENT_SOURCE_DIR}" schemas/options_settings.wgschema)
add_executable(wmoge_exe_sample_options
    main.cpp
    generated/src/options_settings.generated.cpp
    generated/src/registration.generated.cpp)
set_target_properties(wmoge_exe_sample_options PROPERTIES OUTPUT_NAME wmoge_sample_options)
# The program uses only the interface of the plugin, which it loads in shared builds.
target_include_directories(wmoge_exe_sample_options PRIVATE
    generated/include
    plugins/sample_mixer/code/runtime/sample_mixer/include)
target_link_libraries(wmoge_exe_sample_options PRIVATE wmoge::engine wmoge_compiler)
foreach(module project serialization_tools reflection schema_tools)
    if(TARGET wmoge::${module})
        target_link_libraries(wmoge_exe_sample_options PRIVATE $<$<NOT:$<CONFIG:Shipping>>:wmoge::${module}>)
    endif()
endforeach()
wmoge_select_plugins(wmoge_exe_sample_options sample_mixer)
wmoge_add_project(options "${CMAKE_CURRENT_SOURCE_DIR}")
