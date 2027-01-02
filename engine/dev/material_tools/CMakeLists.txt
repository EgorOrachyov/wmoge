wmoge_add_module(
    NAME material_tools DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/material_tools/material_graph.hpp
        include/wmoge/material_tools/material_types.hpp
        include/wmoge/material_tools/screen_effect_graph.hpp
        include/wmoge/material_tools/shader_graph.hpp
    PRIVATE_SOURCES
        src/material_graph.cpp
        src/material_types.cpp
        src/screen_effect_graph.cpp
        src/shader_graph.cpp
    PUBLIC_DEPS asset_tools cooking core reflection render schema_tools serialization_tools
    PRIVATE_DEPS shader shader_tools
)

# Cooking compiles the engine shaders together with the code of a graph.
target_include_directories(wmoge_module_material_tools PRIVATE "${wmoge_SOURCE_DIR}/engine/generated/include")
target_compile_definitions(wmoge_module_material_tools PRIVATE "WG_ENGINE_FOLDER=\"${wmoge_SOURCE_DIR}/engine\"")

if(WG_BUILD_TESTS)
    add_subdirectory(tests)
endif()
