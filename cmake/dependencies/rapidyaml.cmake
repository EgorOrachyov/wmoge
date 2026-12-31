# YAML for development modules only. Errors arrive through a callback that must not return.
add_library(wmoge_dep_rapidyaml STATIC EXCLUDE_FROM_ALL
    deps/rapidyaml/ext/c4core/src/c4/base64.cpp
    deps/rapidyaml/ext/c4core/src/c4/char_traits.cpp
    deps/rapidyaml/ext/c4core/src/c4/error.cpp
    deps/rapidyaml/ext/c4core/src/c4/format.cpp
    deps/rapidyaml/ext/c4core/src/c4/language.cpp
    deps/rapidyaml/ext/c4core/src/c4/memory_resource.cpp
    deps/rapidyaml/ext/c4core/src/c4/memory_util.cpp
    deps/rapidyaml/ext/c4core/src/c4/utf.cpp
    deps/rapidyaml/src/c4/yml/common.cpp
    deps/rapidyaml/src/c4/yml/node.cpp
    deps/rapidyaml/src/c4/yml/parse.cpp
    deps/rapidyaml/src/c4/yml/preprocess.cpp
    deps/rapidyaml/src/c4/yml/tree.cpp)
add_library(wmoge::deps::rapidyaml ALIAS wmoge_dep_rapidyaml)
target_include_directories(wmoge_dep_rapidyaml SYSTEM PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/deps/rapidyaml/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/deps/rapidyaml/ext/c4core/src")
target_compile_features(wmoge_dep_rapidyaml PRIVATE cxx_std_20)
# Its assertions stop in the debugger instead of reporting errors.
target_compile_definitions(wmoge_dep_rapidyaml PRIVATE NDEBUG)
_wmoge_configure_vendor(wmoge_dep_rapidyaml)
if(MSVC)
    target_compile_options(wmoge_dep_rapidyaml PRIVATE ${_wmoge_vendor_exception_flag})
endif()
