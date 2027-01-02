add_executable(wmoge_exe_asset_tool src/gpu_host.cpp src/gpu_host.hpp src/main.cpp)
set_target_properties(wmoge_exe_asset_tool PROPERTIES OUTPUT_NAME wmoge_asset_tool)
target_link_libraries(wmoge_exe_asset_tool PRIVATE
    wmoge::engine wmoge::project wmoge::material_tools wmoge::shader_tools wmoge::mesh_tools wmoge::texture_tools wmoge::scene_tools wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools wmoge::reflection
    wmoge::schema_tools wmoge_compiler)
wmoge_link_plugins(wmoge_exe_asset_tool light_baking rhi_vulkan)
add_dependencies(wmoge_exe_asset_tool wmoge_engine_assets)

# The tool cooks with the shaders in share/. Only baking needs the compiled ones of the target wmoge_shaders.
set_target_properties(wmoge_exe_asset_tool PROPERTIES INSTALL_RPATH
    "$<IF:$<PLATFORM_ID:Darwin>,@loader_path,$ORIGIN>/../../lib/$<CONFIG>")
set(targets wmoge_exe_asset_tool)
if(WG_BUILD_SHARED)
    list(APPEND targets wmoge_plugin_light_baking wmoge_plugin_rhi_vulkan)
endif()
install(TARGETS ${targets} CONFIGURATIONS Debug Development
    RUNTIME DESTINATION bin/$<CONFIG>
    LIBRARY DESTINATION lib/$<CONFIG>
    ARCHIVE DESTINATION lib/$<CONFIG>)
foreach(license assimp/LICENSE compressonator/license/corelicense.txt dxc/LICENSE.TXT rapidyaml/LICENSE.txt
        mikktspace/LICENSE vma/LICENSE.txt volk/LICENSE.md vulkan_headers/LICENSE.md)
    string(REGEX MATCH "^[^/]+" name "${license}")
    install(FILES "${wmoge_SOURCE_DIR}/deps/${license}" DESTINATION licenses RENAME ${name}.txt
        CONFIGURATIONS Debug Development)
endforeach()
install(FILES "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/engine.wgshaders"
    "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/shaders/light_baking.wgshaders"
    DESTINATION bin/$<CONFIG>/shaders CONFIGURATIONS Debug Development OPTIONAL)
