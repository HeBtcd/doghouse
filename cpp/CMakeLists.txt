cmake_minimum_required(VERSION 3.20)
project(blackbox_arena LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(blackbox_arena INTERFACE)
target_include_directories(blackbox_arena INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../dogrun/dog-fold/runtime/cpp-test/ue-shim"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../dogrun/dog-fold/runtime/ue"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../dynamics/cpp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../cadence/cpp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../ledger/cpp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../blackbox-spatial/cpp/include"
)
target_compile_features(blackbox_arena INTERFACE cxx_std_20)

enable_testing()
add_executable(blackbox_arena_e2e tests/main.cpp)
target_link_libraries(blackbox_arena_e2e PRIVATE blackbox_arena)
if(MSVC)
    target_compile_options(blackbox_arena_e2e PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(blackbox_arena_e2e PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME blackbox_arena_e2e COMMAND blackbox_arena_e2e)
