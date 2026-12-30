include(CMakePackageConfigHelpers)
set(package_dir lib/cmake/wmoge)
set(exports wmoge_engine)
if(_wmoge_profile_configs)
    list(APPEND exports wmoge_dep_tracy)
    install(TARGETS TracyClient EXPORT wmogeTargets
        CONFIGURATIONS ${_wmoge_profile_configs}
        RUNTIME DESTINATION bin/$<CONFIG>
        LIBRARY DESTINATION lib/$<CONFIG>
        ARCHIVE DESTINATION lib/$<CONFIG>)
    install(DIRECTORY deps/tracy/public/ DESTINATION include/tracy
        CONFIGURATIONS ${_wmoge_profile_configs}
        FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
    install(FILES deps/tracy/LICENSE DESTINATION licenses RENAME tracy.txt
        CONFIGURATIONS ${_wmoge_profile_configs})
endif()
if(NOT WG_BUILD_SHARED)
    list(APPEND exports wmoge_dep_lz4)
endif()
install(TARGETS ${exports} EXPORT wmogeTargets
    RUNTIME DESTINATION bin/$<CONFIG>
    LIBRARY DESTINATION lib/$<CONFIG>
    ARCHIVE DESTINATION lib/$<CONFIG>
    FILE_SET HEADERS DESTINATION include)
install(FILES "${WG_GENERATED}/wmoge/core/config.hpp"
    "${PROJECT_BINARY_DIR}/generated/common/wmoge/core/export.hpp"
    DESTINATION include/$<CONFIG>/wmoge/core)
install(EXPORT wmogeTargets NAMESPACE wmoge:: DESTINATION ${package_dir})
configure_package_config_file(cmake/wmogeConfig.cmake.in "${PROJECT_BINARY_DIR}/wmogeConfig.cmake"
    INSTALL_DESTINATION ${package_dir})
install(FILES "${PROJECT_BINARY_DIR}/wmogeConfig.cmake" DESTINATION ${package_dir})
file(READ deps/lz4/lz4.cpp source LIMIT 4096)
string(FIND "${source}" "*/" end)
math(EXPR end "${end} - 2")
string(SUBSTRING "${source}" 2 ${end} notice)
file(CONFIGURE OUTPUT "${PROJECT_BINARY_DIR}/generated/lz4.txt" CONTENT "@notice@" @ONLY)
install(FILES LICENSE.md "${PROJECT_BINARY_DIR}/generated/lz4.txt" DESTINATION licenses)
