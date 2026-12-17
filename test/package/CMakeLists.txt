# A project that uses an installed vrpc-hpp, see test.sh
cmake_minimum_required(VERSION 3.14)
project(vrpc-hpp-package-test LANGUAGES CXX)

find_package(vrpc 3.2 REQUIRED)

add_executable(program program.cpp)
target_link_libraries(program PRIVATE vrpc::vrpc)

add_library(plugin MODULE plugin.cpp)
target_link_libraries(plugin PRIVATE vrpc::vrpc)
set_target_properties(plugin PROPERTIES PREFIX "" SUFFIX ".so")
