set(asset_fixtures schemas/fixture.wgschema)
_wmoge_add_generation(asset_test wmoge_exe_schema_compiler "${CMAKE_CURRENT_SOURCE_DIR}"
    asset_test generated ${asset_fixtures})
add_executable(wmoge_asset_tests
    asset_system_test.cpp
    asset_test_utils.hpp
    cooking_test.cpp
    cooking_test_utils.hpp
    import_test.cpp
    package_test.cpp
    generated/src/fixture.generated.cpp
    generated/src/registration.generated.cpp)
target_include_directories(wmoge_asset_tests PRIVATE generated/include)
target_link_libraries(wmoge_asset_tests PRIVATE
    wmoge::engine wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools wmoge::reflection wmoge::schema_tools
    wmoge_compiler wmoge::deps::gtest_main)
add_test(NAME wmoge_asset_tests COMMAND wmoge_asset_tests)
add_test(NAME wmoge_asset_check COMMAND wmoge_exe_schema_compiler asset_test generated ${asset_fixtures} --check
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
if(_multi)
    set_tests_properties(wmoge_asset_tests wmoge_asset_check PROPERTIES DISABLED "$<CONFIG:Shipping>")
endif()
_wmoge_exclude_from_shipping(wmoge_asset_tests)
