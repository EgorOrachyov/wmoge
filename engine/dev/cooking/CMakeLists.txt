wmoge_add_module(
    NAME cooking DOMAIN dev
    PUBLIC_HEADERS
        include/wmoge/cooking/asset_processor.hpp
        include/wmoge/cooking/asset_tool.hpp
        include/wmoge/cooking/content_cooker.hpp
        include/wmoge/cooking/cooker.hpp
        include/wmoge/cooking/gpu_worker.hpp
        include/wmoge/cooking/package_writer.hpp
    PRIVATE_SOURCES
        generated/src/registration.generated.cpp
        generated/src/roots_file.generated.cpp
        src/asset_library.cpp
        src/asset_library_internal.hpp
        src/asset_processor.cpp
        src/asset_tool.cpp
        src/content_cooker.cpp
        src/cooker.cpp
        src/gpu_worker.cpp
        src/package_writer.cpp
    PUBLIC_DEPS asset asset_tools core ddc io jobs reflection rhi schema_tools serialization_tools
    PRIVATE_DEPS compression schema serialization
    SCHEMAS schemas/roots_file.wgschema
)
target_include_directories(wmoge_module_cooking PUBLIC generated/include)
