cmake_minimum_required(VERSION 3.30)

project(GEB_Project LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(get_cpm)
include(dependencies)
include(shaders)

add_subdirectory(common)
add_subdirectory(renderer)
add_subdirectory(app)
