
cmake_minimum_required(VERSION 3.16)

project(ReliableAgentRuntime
    VERSION 1.0
    LANGUAGES CXX
)

add_library(runtime
    src/execution_attempt.cpp
)

target_include_directories(runtime
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(runtime
    PUBLIC
        cxx_std_17
)

