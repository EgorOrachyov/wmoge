add_executable(wmoge_exe_plugin_checker src/main.cpp)
set_target_properties(wmoge_exe_plugin_checker PROPERTIES OUTPUT_NAME wmoge_plugin_checker)
target_link_libraries(wmoge_exe_plugin_checker PRIVATE
    wmoge::engine wmoge::project wmoge::serialization_tools wmoge::reflection wmoge::schema_tools
    wmoge_compiler)
