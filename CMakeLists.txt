
cmake_minimum_required(VERSION 3.16)

project(ReliableAgentRuntime
    VERSION 1.0
    LANGUAGES CXX
)

add_library(runtime
    src/execution_attempt.cpp
    src/lifecycle_authorization.cpp
    src/operation.cpp
    src/operation_factory.cpp
    src/attempt_creation_authorization.cpp
    src/attempt_status_update_authorization.cpp
)

target_include_directories(runtime
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(runtime
    PUBLIC
        cxx_std_17
)

add_library(move_semantics_check OBJECT
    tests/move_semantics_check.cpp
)

target_include_directories(move_semantics_check
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(move_semantics_check
    PRIVATE
        cxx_std_17
)
