wmoge_schema_inputs(streaming "${CMAKE_CURRENT_SOURCE_DIR}" schemas/streaming.wgschema DEPS world)
add_executable(wmoge_exe_sample_streaming
    main.cpp
    viewer.cpp
    viewer.hpp
    generated/src/registration.generated.cpp
    generated/src/streaming.generated.cpp)
set_target_properties(wmoge_exe_sample_streaming PROPERTIES OUTPUT_NAME wmoge_sample_streaming)
target_include_directories(wmoge_exe_sample_streaming PRIVATE generated/include)
target_link_libraries(wmoge_exe_sample_streaming PRIVATE
    wmoge::engine wmoge::project wmoge::scene_tools wmoge::material_tools wmoge::mesh_tools wmoge::texture_tools
    wmoge::shader_tools wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools
    wmoge::reflection wmoge::schema_tools wmoge_compiler)
wmoge_link_plugins(wmoge_exe_sample_streaming rhi_vulkan)
_wmoge_exclude_from_shipping(wmoge_exe_sample_streaming)
