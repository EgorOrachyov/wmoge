add_executable(wmoge_exe_project_cooker src/main.cpp)
set_target_properties(wmoge_exe_project_cooker PROPERTIES OUTPUT_NAME wmoge_project_cooker)
target_link_libraries(wmoge_exe_project_cooker PRIVATE
    wmoge::engine wmoge::project wmoge::serialization_tools wmoge::reflection wmoge::schema_tools
    wmoge_compiler)
