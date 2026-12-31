set(scene_fixtures schemas/fixture.wgschema)
_wmoge_add_generation(scene_test wmoge_exe_schema_compiler "${CMAKE_CURRENT_SOURCE_DIR}"
    scene_test generated ${scene_fixtures})
add_executable(wmoge_scene_tools_tests
    scene_compiler_test.cpp
    scene_cooking_test.cpp
    scene_test_utils.hpp
    generated/src/fixture.generated.cpp
    generated/src/registration.generated.cpp)
target_include_directories(wmoge_scene_tools_tests PRIVATE generated/include)
target_link_libraries(wmoge_scene_tools_tests PRIVATE
    wmoge::engine wmoge::scene_tools wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools
    wmoge::reflection wmoge::schema_tools wmoge_compiler wmoge::deps::gtest_main)
add_test(NAME wmoge_scene_tools_tests COMMAND wmoge_scene_tools_tests)
add_test(NAME wmoge_scene_tools_check COMMAND wmoge_exe_schema_compiler scene_test generated ${scene_fixtures} --check
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
if(_multi)
    set_tests_properties(wmoge_scene_tools_tests wmoge_scene_tools_check PROPERTIES DISABLED "$<CONFIG:Shipping>")
endif()
_wmoge_exclude_from_shipping(wmoge_scene_tools_tests)
