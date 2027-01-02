add_executable(wmoge_mesh_tools_tests mesh_tools_test.cpp import_test.cpp)
target_link_libraries(wmoge_mesh_tools_tests PRIVATE
    wmoge::engine wmoge::mesh_tools wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools
    wmoge::reflection wmoge::schema_tools wmoge_compiler wmoge::deps::gtest_main
    wmoge::deps::mikktspace)
add_test(NAME wmoge_mesh_tools_tests COMMAND wmoge_mesh_tools_tests)
if(_multi)
    set_tests_properties(wmoge_mesh_tools_tests PROPERTIES DISABLED "$<CONFIG:Shipping>")
endif()
