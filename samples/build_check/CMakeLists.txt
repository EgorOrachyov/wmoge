cmake_minimum_required(VERSION 3.28)
project(wmoge_consumer LANGUAGES CXX)

if(WG_SOURCE_DIR)
    add_subdirectory("${WG_SOURCE_DIR}" wmoge)
else()
    find_package(wmoge CONFIG REQUIRED)
endif()

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE wmoge::engine)
set_target_properties(consumer PROPERTIES CXX_EXTENSIONS OFF
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>$<$<BOOL:${WG_BUILD_SHARED}>:DLL>")
if(WIN32 AND WG_BUILD_SHARED)
    add_custom_command(TARGET consumer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:consumer> $<TARGET_FILE_DIR:consumer>
        COMMAND_EXPAND_LISTS
        VERBATIM)
endif()
