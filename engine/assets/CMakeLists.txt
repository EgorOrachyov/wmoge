# Content that several games share. Tools find the copy beside them as the content root `engine`.
set(files
    effects/damage.wgscreenfx
    effects/distortion.wgscreenfx)

# One command replaces the whole folder, because a renamed asset must not stay there with the same ID.
set(output "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/assets")
set(stamp "${CMAKE_CURRENT_BINARY_DIR}/assets.stamp")
set(commands COMMAND ${CMAKE_COMMAND} -E rm -rf "${output}")
set(sources "")
foreach(file IN LISTS files)
    get_filename_component(folder "${file}" DIRECTORY)
    list(APPEND sources "${CMAKE_CURRENT_SOURCE_DIR}/${file}")
    list(APPEND commands
        COMMAND ${CMAKE_COMMAND} -E make_directory "${output}/${folder}"
        COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/${file}" "${output}/${file}")
    install(FILES ${file} DESTINATION bin/$<CONFIG>/assets/${folder} CONFIGURATIONS Debug Development)
endforeach()
add_custom_command(OUTPUT "${stamp}" ${commands}
    COMMAND ${CMAKE_COMMAND} -E touch "${stamp}"
    DEPENDS ${sources}
    VERBATIM)
add_custom_target(wmoge_engine_assets ALL DEPENDS "${stamp}")
