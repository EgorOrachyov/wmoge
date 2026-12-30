wmoge_add_module(
    NAME jobs DOMAIN runtime LAYER 1
    PUBLIC_HEADERS
        include/wmoge/jobs/job_context.hpp
        include/wmoge/jobs/job_graph.hpp
        include/wmoge/jobs/job_registry.hpp
        include/wmoge/jobs/job_system.hpp
        include/wmoge/jobs/jobs_services.hpp
        include/wmoge/jobs/nested.hpp
        include/wmoge/jobs/priority.hpp
        include/wmoge/jobs/task.hpp
    PRIVATE_SOURCES
        src/job_context.cpp
        src/job_graph.cpp
        src/job_registry.cpp
        src/job_system.cpp
        src/jobs_services.cpp
        src/log.cpp
        src/log_internal.hpp
        src/nested.cpp
        src/scheduler.cpp
        src/scheduler_internal.hpp
        src/worker_group.cpp
        src/worker_group_internal.hpp
    PUBLIC_DEPS core di platform
)

if(WG_BUILD_TESTS)
    add_executable(wmoge_jobs_tests
        tests/job_graph_test.cpp
        tests/job_system_test.cpp
        tests/nested_test.cpp
        tests/task_test.cpp)
    target_link_libraries(wmoge_jobs_tests PRIVATE wmoge::engine wmoge_compiler wmoge::deps::gtest_main)
    add_test(NAME wmoge_jobs_tests COMMAND wmoge_jobs_tests)
endif()
