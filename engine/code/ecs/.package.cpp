#include "ecs/.package.hpp"
#include "ecs/ecs_config.hpp"
#include "ecs/ecs_entity.hpp"

namespace wmoge {
    void package_init_ecs(class IocContainer& ioc) {
        rtti_type<EcsEntity>();
        rtti_type<EcsEntityInfo>();
        rtti_type<EcsSection>();
        rtti_type<EcsSectionSystem>();
        rtti_type<EcsSectionGroup>();
        rtti_type<EcsConfigDesc>();
        rtti_type<EcsConfig>();
    }

    void package_terminate_ecs(class IocContainer& ioc) {
    }
}// namespace wmoge