# Standard files of the runtime. A project replaces them with files of the same path.
wmoge_stage_runtime_files(engine runtime frame_headless.yaml)
install(FILES frame_headless.yaml DESTINATION bin/$<CONFIG>/runtime)
