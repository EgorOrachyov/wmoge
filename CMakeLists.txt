cmake_minimum_required(VERSION 3.28)
project(wmoge LANGUAGES C CXX)

include(cmake/wmoge_options.cmake)
include(cmake/wmoge_platform.cmake)
include(cmake/wmoge_compiler.cmake)
include(cmake/wmoge_module.cmake)
include(cmake/wmoge_modules.cmake)
include(cmake/wmoge_dependencies.cmake)

if(WG_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(engine/code/runtime/core)
add_subdirectory(engine/code/runtime/math)
add_subdirectory(engine/code/runtime/di)
add_subdirectory(engine/code/runtime/platform)
add_subdirectory(engine/code/runtime/io)
add_subdirectory(engine/code/runtime/jobs)
add_subdirectory(engine/code/runtime/compression)
add_subdirectory(engine/code/runtime/rhi)
wmoge_resolve_modules()

if(WG_BUILD_SHARED)
    add_library(wmoge_engine SHARED)
else()
    add_library(wmoge_engine STATIC)
endif()
add_library(wmoge::engine ALIAS wmoge_engine)
set_target_properties(wmoge_engine PROPERTIES EXPORT_NAME engine)
target_compile_features(wmoge_engine PUBLIC cxx_std_20)
wmoge_compose(wmoge_engine runtime)

include(GenerateExportHeader)
generate_export_header(wmoge_engine
    EXPORT_MACRO_NAME WG_ENGINE_API
    EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/generated/common/wmoge/core/export.hpp")
configure_file(cmake/config.hpp.in generated/config.hpp.in @ONLY)
file(GENERATE OUTPUT "${WG_GENERATED}/wmoge/core/config.hpp"
    INPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/config.hpp.in")

if(WG_BUILD_SAMPLES)
    add_executable(wmoge_exe_sample_build samples/build_check/main.cpp)
    set_target_properties(wmoge_exe_sample_build PROPERTIES OUTPUT_NAME wmoge_sample_build)
    target_link_libraries(wmoge_exe_sample_build PRIVATE wmoge::engine wmoge_compiler)

    add_executable(wmoge_exe_sample_windows samples/windows/main.cpp)
    set_target_properties(wmoge_exe_sample_windows PROPERTIES OUTPUT_NAME wmoge_sample_windows)
    target_link_libraries(wmoge_exe_sample_windows PRIVATE wmoge::engine wmoge_compiler)
endif()

if(PROJECT_IS_TOP_LEVEL)
    include(cmake/wmoge_install.cmake)
endif()
