# Builds the tests that need no broker, through the library's own CMake target:
#
#   cmake -S test -B build && cmake --build build --config Release
#   ctest --test-dir build -C Release --output-on-failure
#
# The options of the library apply, e.g. -DVRPC_WITH_TLS=ON
cmake_minimum_required(VERSION 3.14)
project(vrpc-hpp-tests LANGUAGES CXX)

add_subdirectory(.. vrpc-hpp)
enable_testing()

foreach(test IN ITEMS meta/nosideeffects worker/worker)
  get_filename_component(name ${test} NAME)
  add_executable(${name} ${test}.cpp)
  target_link_libraries(${name} PRIVATE vrpc::vrpc)
  if(MSVC)
    # More sections than an object file holds by default
    target_compile_options(${name} PRIVATE /bigobj)
  endif()
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endforeach()
