#include ".package.hpp"

#include "ecs/.package.hpp"

namespace wmoge {
    void package_init_engine(class IocContainer& ioc) {
        package_init_ecs(ioc);
    }

    void package_terminate_engine(class IocContainer& ioc) {
        package_terminate_ecs(ioc);
    }
}// namespace wmoge