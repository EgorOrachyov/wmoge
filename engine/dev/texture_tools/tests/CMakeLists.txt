add_executable(wmoge_texture_tools_tests test_images.hpp texture_tools_test.cpp import_test.cpp)
target_link_libraries(wmoge_texture_tools_tests PRIVATE
    wmoge::engine wmoge::texture_tools wmoge::cooking wmoge::asset_tools wmoge::ddc wmoge::serialization_tools
    wmoge::reflection wmoge::schema_tools wmoge_compiler wmoge::deps::cmp_core wmoge::deps::gtest_main)
add_test(NAME wmoge_texture_tools_tests COMMAND wmoge_texture_tools_tests)
if(_multi)
    set_tests_properties(wmoge_texture_tools_tests PROPERTIES DISABLED "$<CONFIG:Shipping>")
endif()
