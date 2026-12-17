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

function(add_test_program name source)
  add_executable(${name} ${source})
  target_link_libraries(${name} PRIVATE vrpc::vrpc)
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  if(MSVC)
    # More sections than an object file holds by default
    target_compile_options(${name} PRIVATE /bigobj)
  endif()
endfunction()

foreach(test IN ITEMS meta/nosideeffects adapter/adapter adapter/events
                      adapter/macros adapter/docs worker/worker worker/options)
  get_filename_component(name ${test} NAME)
  add_test_program(${name} ${test}.cpp)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endforeach()

# Compiled only: it needs a broker, which agent/test.sh brings along
add_test_program(agent agent/agent.cpp)
