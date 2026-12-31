# Interface headers only. Tools load the compiler from the installed Vulkan SDK.
add_library(wmoge_dep_dxc INTERFACE)
add_library(wmoge::deps::dxc ALIAS wmoge_dep_dxc)
set_property(TARGET wmoge_dep_dxc PROPERTY WG_COMPILE_ONLY TRUE)
target_include_directories(wmoge_dep_dxc SYSTEM INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/deps/dxc/include")
