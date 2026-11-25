cmake_minimum_required(VERSION 3.20)
project(dogpark LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(dogpark INTERFACE)
target_include_directories(dogpark INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../dog-fold/runtime/cpp-test/ue-shim"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../dog-fold/runtime/ue"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../dynamics/cpp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../hertz/cpp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../valence/cpp/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../kinematics/cpp/include"
)
target_compile_features(dogpark INTERFACE cxx_std_20)

enable_testing()
add_executable(dogpark_e2e tests/main.cpp)
target_link_libraries(dogpark_e2e PRIVATE dogpark)
if(MSVC)
    target_compile_options(dogpark_e2e PRIVATE /W4 /WX /permissive-)
else()
    target_compile_options(dogpark_e2e PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_test(NAME dogpark_e2e COMMAND dogpark_e2e)
