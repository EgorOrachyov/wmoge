add_executable(wmoge_exe_shader_compiler src/main.cpp)
set_target_properties(wmoge_exe_shader_compiler PROPERTIES OUTPUT_NAME wmoge_shader_compiler)
target_link_libraries(wmoge_exe_shader_compiler PRIVATE
    wmoge::shader_tools wmoge::engine wmoge_compiler)
install(TARGETS wmoge_exe_shader_compiler RUNTIME DESTINATION bin CONFIGURATIONS Debug Development)
install(FILES ../../deps/rapidyaml/LICENSE.txt DESTINATION licenses RENAME rapidyaml.txt CONFIGURATIONS Debug Development)
