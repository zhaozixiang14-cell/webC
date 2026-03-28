cmake_minimum_required(VERSION 3.15)

project(my_crow)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(OpenSSL REQUIRED)

set(HEAD_PATH ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(HEAD_PATH_MIDDLEWARES ${CMAKE_CURRENT_SOURCE_DIR}/include/Middleware)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)

add_subdirectory(test)