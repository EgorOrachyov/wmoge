set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>$<$<BOOL:${WG_BUILD_SHARED}>:DLL>")
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
add_library(wmoge_compiler INTERFACE)
target_compile_features(wmoge_compiler INTERFACE cxx_std_20)
target_compile_definitions(wmoge_compiler INTERFACE $<$<CONFIG:Shipping>:NDEBUG>)
if(MSVC)
    # Match the MSVC standard library (including chrono) to the engine's no-unwind policy.
    target_compile_definitions(wmoge_compiler INTERFACE _HAS_EXCEPTIONS=0)
    # Move CMake's default /EHsc to vendor targets without changing the cache or parent project.
    if(CMAKE_CXX_FLAGS MATCHES "(^|[ \t])[-/]EHsc([ \t]|$)")
        string(REGEX REPLACE "(^|[ \t])[-/]EHsc([ \t]|$)" " " CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        set(_wmoge_vendor_exception_flag /EHsc)
    endif()
    target_compile_options(wmoge_compiler INTERFACE
        /W4 /utf-8 /GR- /EHs-c- /fp:precise
        "$<$<CXX_COMPILER_ID:MSVC>:/permissive-;/Zc:preprocessor;/Zc:__cplusplus>"
        $<$<BOOL:${WG_ENABLE_WARNINGS_AS_ERRORS}>:/WX>
        $<$<CONFIG:Debug>:/Od>
        $<$<NOT:$<CONFIG:Debug>>:/O2>
        $<$<NOT:$<CONFIG:Shipping>>:/Oy->)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT ProgramDatabase)
    add_link_options(/DEBUG:FULL "$<$<NOT:$<CONFIG:Debug>>:/OPT:REF;/OPT:ICF>")
else()
    target_compile_options(wmoge_compiler INTERFACE
        -Wall -Wextra -Wno-missing-field-initializers -Wpedantic -Wshadow -Wundef -Wconversion
        -fno-exceptions -fno-rtti -fno-fast-math -g
        $<$<BOOL:${WG_ENABLE_WARNINGS_AS_ERRORS}>:-Werror>
        $<$<NOT:$<CONFIG:Shipping>>:-fno-omit-frame-pointer>
        $<$<CONFIG:Debug>:-O0>
        $<$<CONFIG:Development>:-O2>
        $<$<CONFIG:Shipping>:-O3>)
endif()
if(WG_ENABLE_SANITIZERS)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR "Shipping" IN_LIST _selected)
        message(FATAL_ERROR "WG_ENABLE_SANITIZERS requires a Linux Debug or Development build")
    endif()
    # Instrument vendored code too, so that memory and synchronization are tracked across the boundary.
    if(WG_ENABLE_SANITIZERS STREQUAL "ADDRESS")
        add_compile_options(-fsanitize=address)
        add_link_options(-fsanitize=address,undefined)
        target_compile_options(wmoge_compiler INTERFACE -fsanitize=undefined -fno-sanitize-recover=undefined)
    else()
        add_compile_options(-fsanitize=thread)
        add_link_options(-fsanitize=thread)
    endif()
endif()
