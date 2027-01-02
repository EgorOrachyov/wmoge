# Small libraries that only tools use. The only source file that includes stb_image compiles its implementation.
add_library(wmoge_dep_stb_image INTERFACE)
add_library(wmoge::deps::stb_image ALIAS wmoge_dep_stb_image)
target_include_directories(wmoge_dep_stb_image SYSTEM INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/deps/stbimage")

add_library(wmoge_dep_mikktspace STATIC EXCLUDE_FROM_ALL deps/mikktspace/mikktspace.c)
add_library(wmoge::deps::mikktspace ALIAS wmoge_dep_mikktspace)
target_include_directories(wmoge_dep_mikktspace SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/deps/mikktspace")
set_target_properties(wmoge_dep_mikktspace PROPERTIES C_VISIBILITY_PRESET hidden)
_wmoge_configure_vendor(wmoge_dep_mikktspace)
target_compile_options(wmoge_dep_mikktspace PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>)
