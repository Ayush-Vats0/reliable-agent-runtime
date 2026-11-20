
cmake_minimum_required(VERSION 3.16)

project(ReliableAgentRuntime
    VERSION 1.0
    LANGUAGES CXX
)

add_library(runtime
    src/operation/execution_attempt.cpp
    src/operation/lifecycle_authorization.cpp
    src/operation/operation.cpp
    src/operation/operation_factory.cpp
    src/operation/attempt_creation_authorization.cpp
    src/operation/attempt_status_update_authorization.cpp
    src/restriction_registry/restriction_record.cpp
    src/restriction_registry/restriction_activation_authorization.cpp
    src/restriction_registry/restriction_release_authorization.cpp
    src/restriction_registry/restriction_registry.cpp
    src/operation_registry/operation_registry.cpp
)

target_include_directories(runtime
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(runtime
    PUBLIC
        cxx_std_17
)

add_library(tests OBJECT
    tests/operation/move_semantics_check.cpp
    tests/restriction_registry/compile_time_test.cpp
    tests/restriction_registry/foundational_types_check.cpp
    tests/restriction_registry/activation_authorization_compile_time_test.cpp
    tests/restriction_registry/activation_authorization_public_getter_sig_test.cpp
    tests/restriction_registry/restriction_release_authorization_compile_time_test.cpp
    tests/restriction_registry/restriction_release_authorization_public_getter_sig_test.cpp
)

target_include_directories(tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(tests
    PRIVATE
        cxx_std_17
)
