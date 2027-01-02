add_executable(wmoge_material_tools_tests cook_test.cpp graph_test.cpp)
target_link_libraries(wmoge_material_tools_tests PRIVATE
    wmoge::engine wmoge::material_tools wmoge::shader_tools wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools
    wmoge::reflection wmoge::schema_tools wmoge_compiler wmoge::deps::gtest_main)
add_test(NAME wmoge_material_tools_tests COMMAND wmoge_material_tools_tests)
if(_multi)
    set_tests_properties(wmoge_material_tools_tests PROPERTIES DISABLED "$<CONFIG:Shipping>")
endif()
