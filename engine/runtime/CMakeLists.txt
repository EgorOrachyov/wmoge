# Standard files of the runtime. A project replaces them with files of the same path.
set(files
    frame.yaml
    frame_headless.yaml
    groups/begin_logic.yaml
    groups/begin_tick.yaml
    groups/interpolation.yaml
    groups/render_collect.yaml
    groups/transforms.yaml
    worlds/edit.yaml
    worlds/game.yaml
    worlds/headless.yaml
    worlds/preview.yaml)
wmoge_stage_runtime_files(engine runtime ${files})
foreach(file IN LISTS files)
    get_filename_component(folder "${file}" DIRECTORY)
    install(FILES ${file} DESTINATION bin/$<CONFIG>/runtime/${folder})
endforeach()
