set(world_fixtures schemas/fixture.wgschema)
wmoge_schema_inputs(world_test "${CMAKE_CURRENT_SOURCE_DIR}" ${world_fixtures} DEPS world)
add_executable(wmoge_world_tests
    region_test.cpp
    spawn_test.cpp
    world_test.cpp
    world_test_utils.hpp
    generated/src/fixture.generated.cpp
    generated/src/registration.generated.cpp)
target_include_directories(wmoge_world_tests PRIVATE generated/include)
target_link_libraries(wmoge_world_tests PRIVATE
    wmoge::engine wmoge::scene_tools wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools
    wmoge::reflection wmoge::schema_tools wmoge_compiler wmoge::deps::gtest_main)
add_test(NAME wmoge_world_tests COMMAND wmoge_world_tests)
add_test(NAME wmoge_world_check COMMAND wmoge_exe_schema_compiler world_test generated ${world_fixtures} --check
    "$<TARGET_PROPERTY:wmoge_generate_world_test,WG_SCHEMA_ARGS>"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMAND_EXPAND_LISTS)
if(_multi)
    set_tests_properties(wmoge_world_tests wmoge_world_check PROPERTIES DISABLED "$<CONFIG:Shipping>")
endif()
_wmoge_exclude_from_shipping(wmoge_world_tests)
