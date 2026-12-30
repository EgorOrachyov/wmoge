if(_wmoge_profile_configs)
    set(profile_dependency tracy)
endif()

wmoge_add_module(
    NAME core DOMAIN runtime LAYER 0 HEADER_ONLY
    PUBLIC_HEADERS include/wmoge/core/profile.hpp
    PUBLIC_EXTERNAL_DEPS ${profile_dependency}
)
