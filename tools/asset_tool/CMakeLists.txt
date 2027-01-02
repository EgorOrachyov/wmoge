add_executable(wmoge_exe_asset_tool src/gpu_host.cpp src/gpu_host.hpp src/main.cpp)
set_target_properties(wmoge_exe_asset_tool PROPERTIES OUTPUT_NAME wmoge_asset_tool)
target_link_libraries(wmoge_exe_asset_tool PRIVATE
    wmoge::engine wmoge::project wmoge::material_tools wmoge::shader_tools wmoge::mesh_tools wmoge::texture_tools wmoge::scene_tools wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools wmoge::reflection
    wmoge::schema_tools wmoge_compiler)
wmoge_link_plugins(wmoge_exe_asset_tool light_baking rhi_vulkan)
