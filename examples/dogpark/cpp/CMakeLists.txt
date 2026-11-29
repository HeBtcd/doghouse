cmake_minimum_required(VERSION 3.20)
project(dogpark LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(dogpark INTERFACE)
target_include_directories(dogpark INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../../dog-fold/cpp/ue-shim"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../../dog-fold/cpp/ue"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../../../dynamics/cpp/include"
)
target_compile_features(dogpark INTERFACE cxx_std_20)
