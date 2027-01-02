add_executable(wmoge_exe_sample_render main.cpp)
set_target_properties(wmoge_exe_sample_render PROPERTIES OUTPUT_NAME wmoge_sample_render)
target_link_libraries(wmoge_exe_sample_render PRIVATE wmoge_compiler)
wmoge_link_plugins(wmoge_exe_sample_render fsr rhi_vulkan)

# Shipping has no tools, so the sample can only open packages there.
if(TARGET wmoge::mesh_tools)
    target_sources(wmoge_exe_sample_render PRIVATE content.cpp content.hpp)
    add_dependencies(wmoge_exe_sample_render wmoge_engine_assets)
    target_compile_definitions(wmoge_exe_sample_render PRIVATE "$<$<NOT:$<CONFIG:Shipping>>:WG_SAMPLE_COOKS_CONTENT>")
    foreach(_module material_tools mesh_tools texture_tools shader_tools cooking asset_tools ddc serialization_tools reflection schema_tools)
        target_link_libraries(wmoge_exe_sample_render PRIVATE "$<$<NOT:$<CONFIG:Shipping>>:wmoge::${_module}>")
    endforeach()
endif()
