wmoge_add_plugin(
    NAME sample_mixer DOMAIN runtime
    MODULES sample_mixer
    PUBLIC_HEADERS code/runtime/sample_mixer/include/wmoge/sample_mixer/mixer.hpp
    PRIVATE_SOURCES code/runtime/sample_mixer/src/sample_mixer.cpp
    MODULE_DEPS config core di plugin schema
    SCHEMAS code/runtime/sample_mixer/schemas/sample_mixer_settings.wgschema
)
