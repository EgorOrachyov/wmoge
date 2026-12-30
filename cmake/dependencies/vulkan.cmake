# Vulkan-Headers and volk have matching versions. The loader comes from the system, so building needs no SDK.
add_library(wmoge_dep_vulkan_headers INTERFACE)
add_library(wmoge::deps::vulkan_headers ALIAS wmoge_dep_vulkan_headers)
target_include_directories(wmoge_dep_vulkan_headers SYSTEM INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/deps/vulkan_headers/include")

add_library(wmoge_dep_volk STATIC EXCLUDE_FROM_ALL deps/volk/volk.c)
add_library(wmoge::deps::volk ALIAS wmoge_dep_volk)
target_include_directories(wmoge_dep_volk SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/deps/volk")
target_link_libraries(wmoge_dep_volk PUBLIC wmoge::deps::vulkan_headers PRIVATE ${CMAKE_DL_LIBS})
set_target_properties(wmoge_dep_volk PROPERTIES C_VISIBILITY_PRESET hidden)
_wmoge_configure_vendor(wmoge_dep_volk)

# The Vulkan plugin compiles the implementation with its own assertions.
add_library(wmoge_dep_vma INTERFACE)
add_library(wmoge::deps::vma ALIAS wmoge_dep_vma)
target_include_directories(wmoge_dep_vma SYSTEM INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/deps/vma/include")
target_link_libraries(wmoge_dep_vma INTERFACE wmoge::deps::vulkan_headers)
