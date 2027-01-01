# Block compression of textures in tools. BC1 to BC3 are left out, because their result depends on the CPU.
block()
    set(_root "${CMAKE_CURRENT_SOURCE_DIR}/deps/compressonator")
    add_library(wmoge_dep_cmp_core STATIC EXCLUDE_FROM_ALL
        "${_root}/cmp_core/shaders/bc4_encode_kernel.cpp"
        "${_root}/cmp_core/shaders/bc5_encode_kernel.cpp"
        "${_root}/cmp_core/shaders/bc6_encode_kernel.cpp"
        "${_root}/cmp_core/shaders/bc7_encode_kernel.cpp")
    add_library(wmoge::deps::cmp_core ALIAS wmoge_dep_cmp_core)
    target_include_directories(wmoge_dep_cmp_core SYSTEM
        PUBLIC "${_root}/cmp_core/source"
        PRIVATE "${_root}/cmp_core/shaders" "${_root}/applications/_libs/cmp_math")
    target_compile_features(wmoge_dep_cmp_core PRIVATE cxx_std_17)
    _wmoge_configure_vendor(wmoge_dep_cmp_core)
    if(MSVC)
        target_compile_options(wmoge_dep_cmp_core PRIVATE /W0 ${_wmoge_vendor_exception_flag})
    else()
        target_compile_definitions(wmoge_dep_cmp_core PRIVATE _LINUX)
        target_compile_options(wmoge_dep_cmp_core PRIVATE -w)
    endif()
endblock()
