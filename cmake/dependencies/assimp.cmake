# Assimp for importing meshes in tools. Only the readers for FBX, glTF and OBJ are compiled.
block()
    set(_root "${CMAKE_CURRENT_SOURCE_DIR}/deps/assimp")
    set(_generated "${CMAKE_CURRENT_BINARY_DIR}/generated/assimp")
    set(ASSIMP_DOUBLE_PRECISION OFF)
    configure_file("${_root}/include/assimp/config.h.in" "${_generated}/assimp/config.h")
    set(GIT_COMMIT_HASH 0)
    set(GIT_BRANCH "")
    set(ASSIMP_VERSION_MAJOR 5)
    set(ASSIMP_VERSION_MINOR 2)
    set(ASSIMP_VERSION_PATCH 5)
    set(ASSIMP_PACKAGE_VERSION 0)
    configure_file("${_root}/revision.h.in" "${_generated}/revision.h")
    configure_file("${_root}/contrib/zlib/zconf.h.included" "${_generated}/zconf.h" COPYONLY)

    file(GLOB _sources CONFIGURE_DEPENDS
        "${_root}/code/CApi/CInterfaceIOWrapper.cpp"
        "${_root}/code/Common/*.cpp"
        "${_root}/code/Geometry/*.cpp"
        "${_root}/code/Material/*.cpp"
        "${_root}/code/PostProcessing/*.cpp"
        "${_root}/code/AssetLib/FBX/*.cpp"
        "${_root}/code/AssetLib/glTF/*.cpp"
        "${_root}/code/AssetLib/glTF2/*.cpp"
        "${_root}/code/AssetLib/Obj/*.cpp"
        "${_root}/contrib/clipper/*.cpp"
        "${_root}/contrib/poly2tri/poly2tri/*/*.cc"
        "${_root}/contrib/unzip/*.c"
        "${_root}/contrib/zlib/*.c")
    list(FILTER _sources EXCLUDE REGEX "Export")
    add_library(wmoge_dep_assimp STATIC EXCLUDE_FROM_ALL ${_sources})
    add_library(wmoge::deps::assimp ALIAS wmoge_dep_assimp)
    target_include_directories(wmoge_dep_assimp SYSTEM
        PUBLIC "${_root}/include" "${_generated}"
        PRIVATE "${_root}" "${_root}/code" "${_root}/contrib" "${_root}/contrib/pugixml/src"
            "${_root}/contrib/rapidjson/include" "${_root}/contrib/unzip" "${_root}/contrib/utf8cpp/source"
            "${_root}/contrib/zlib")

    foreach(_format 3DS 3D 3MF AC AMF ASE ASSBIN B3D BLEND BVH C4D COB COLLADA CSM DXF HMP IFC IQM IRRMESH IRR LWO LWS M3D
            MD2 MD3 MD5 MDC MDL MMD MS3D NDO NFF OFF OGRE OPENGEX PLY Q3BSP Q3D RAW SIB SMD STEP STL TERRAGEN X3D XGL X)
        target_compile_definitions(wmoge_dep_assimp PRIVATE ASSIMP_BUILD_NO_${_format}_IMPORTER)
    endforeach()
    target_compile_definitions(wmoge_dep_assimp PRIVATE
        ASSIMP_BUILD_NO_EXPORT
        ASSIMP_BUILD_NO_OWN_ZLIB
        OPENDDL_STATIC_LIBARY
        RAPIDJSON_HAS_STDSTRING=1
        RAPIDJSON_NOMEMBERITERATORCLASS
        _CRT_NONSTDC_NO_DEPRECATE
        _CRT_SECURE_NO_WARNINGS
        _SCL_SECURE_NO_WARNINGS)
    target_compile_features(wmoge_dep_assimp PRIVATE cxx_std_17)
    _wmoge_configure_vendor(wmoge_dep_assimp)
    if(MSVC)
        target_compile_options(wmoge_dep_assimp PRIVATE /bigobj /W0
            $<$<COMPILE_LANGUAGE:CXX>:${_wmoge_vendor_exception_flag}>)
    else()
        target_compile_definitions(wmoge_dep_assimp PRIVATE HAVE_UNISTD_H)
        target_compile_options(wmoge_dep_assimp PRIVATE -w)
        if(APPLE)
            # The old zlib replaces fdopen with a macro that breaks the system headers, unless one exists.
            target_compile_definitions(wmoge_dep_assimp PRIVATE fdopen=fdopen)
        endif()
    endif()
endblock()
