cmake_minimum_required(VERSION 3.15)
project(geoml_cpp_example LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenCASCADE CONFIG REQUIRED)
find_package(geoml CONFIG REQUIRED)

add_executable(example main.cpp)
target_include_directories(example PRIVATE ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(example PRIVATE geoml)
