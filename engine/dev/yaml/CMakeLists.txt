# Adapter for the development modules that read YAML. rapidyaml reports errors only through exceptions, so this target is
# compiled with them and catches all of them.
add_library(wmoge_yaml STATIC src/yaml.cpp include/wmoge/yaml/yaml.hpp)
add_library(wmoge::deps::yaml ALIAS wmoge_yaml)
target_compile_features(wmoge_yaml PRIVATE cxx_std_20)
target_include_directories(wmoge_yaml PUBLIC include PRIVATE ../../runtime/core/include)
target_link_libraries(wmoge_yaml PRIVATE wmoge::deps::rapidyaml)
if(MSVC)
    target_compile_options(wmoge_yaml PRIVATE /W4 /utf-8 ${_wmoge_vendor_exception_flag})
else()
    target_compile_options(wmoge_yaml PRIVATE -Wall -Wextra)
endif()
