cmake_minimum_required(VERSION 3.14)

# Define the project and its version (derived from vrpc/adapter.hpp)
project(vrpc-hpp VERSION 3.2.0 LANGUAGES CXX)

# ==============================================================================
# HOW TO CONSUME THIS LIBRARY (Instructions for End-Users)
# ==============================================================================
# You have three ways to use this library in your own project:
#
# 1. Via FetchContent (Recommended):
#    include(FetchContent)
#    FetchContent_Declare(vrpc GIT_REPOSITORY https://github.com/heisenware/vrpc-hpp.git GIT_TAG v3.2.0)
#    FetchContent_MakeAvailable(vrpc)
#    target_link_libraries(my_app PRIVATE vrpc::vrpc)
#
# 2. Via Submodule:
#    add_subdirectory(path/to/vrpc-hpp)
#    target_link_libraries(my_app PRIVATE vrpc::vrpc)
#
# 3. Via System Install:
#    find_package(vrpc REQUIRED)
#    target_link_libraries(my_app PRIVATE vrpc::vrpc)
# ==============================================================================


# ------------------------------------------------------------------------------
# 1. Target Definition
# ------------------------------------------------------------------------------
# vrpc-hpp is a header-only library, which in CMake is called an "INTERFACE" library.
add_library(vrpc INTERFACE)

# Create an alias target (vrpc::vrpc) so the library can be consumed the same way
# regardless of whether it's pulled in via add_subdirectory() or find_package().
add_library(vrpc::vrpc ALIAS vrpc)

# vrpc-hpp requires at least C++14. This forces any consuming application to
# compile with at least -std=c++14.
target_compile_features(vrpc INTERFACE cxx_std_14)


# ------------------------------------------------------------------------------
# 2. Base Include Directories
# ------------------------------------------------------------------------------
# Tell CMake where the core library headers are located.
# - BUILD_INTERFACE: Used when compiling directly from the source tree.
# - INSTALL_INTERFACE: Used when the user installs the library to their system.
target_include_directories(vrpc INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)


# ------------------------------------------------------------------------------
# 3. Boost Dependency Resolution
# ------------------------------------------------------------------------------
# We bundle the Boost headers vrpc needs. To avoid that two versions of Boost end
# up in one program, the system's Boost is used if there is one. Only its headers
# are needed, no compiled library. Users can force the bundled version via the
# VRPC_USE_BUNDLED_BOOST option.

option(VRPC_USE_BUNDLED_BOOST "Force vrpc-hpp to use its internal bundled Boost headers" OFF)

if(NOT VRPC_USE_BUNDLED_BOOST)
    if(POLICY CMP0167)
        # Boost brings its own package configuration since 1.70
        cmake_policy(SET CMP0167 NEW)
    endif()
    find_package(Boost 1.71 QUIET)
endif()

if(Boost_FOUND AND NOT VRPC_USE_BUNDLED_BOOST)
    message(STATUS "vrpc-hpp: Using system-installed Boost ${Boost_VERSION}")
    set(VRPC_USES_SYSTEM_BOOST ON)
    target_link_libraries(vrpc INTERFACE Boost::boost)
else()
    message(STATUS "vrpc-hpp: Using internal bundled Boost headers")
    set(VRPC_USES_SYSTEM_BOOST OFF)

    # Expose the bundled boost directory so <boost/...> includes resolve correctly.
    # As the headers of a system library, they cause no warnings in your project.
    target_include_directories(vrpc SYSTEM INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/vrpc/boost>
        $<INSTALL_INTERFACE:include/vrpc/boost>
    )
endif()


# ------------------------------------------------------------------------------
# 4. Optional Library Features (Macros)
# ------------------------------------------------------------------------------

# Feature: TLS / SSL support (VRPC_USE_TLS)
option(VRPC_WITH_TLS "Enable TLS/SSL support via OpenSSL" OFF)
if(VRPC_WITH_TLS)
    find_package(OpenSSL REQUIRED)

    # Define the macro for the C++ code
    target_compile_definitions(vrpc INTERFACE VRPC_USE_TLS)

    # Automatically link OpenSSL for any consumer of vrpc::vrpc
    target_link_libraries(vrpc INTERFACE OpenSSL::SSL OpenSSL::Crypto)
    message(STATUS "vrpc-hpp: TLS support ENABLED")
endif()

# Feature: Dynamic Plugin Loading (VRPC_WITH_DL), the agent's option -l
option(VRPC_WITH_DL "Enable dynamic plugin loading support" OFF)
if(VRPC_WITH_DL AND NOT WIN32)
    target_compile_definitions(vrpc INTERFACE VRPC_WITH_DL)

    # On Linux/macOS, we must link against libdl
    target_link_libraries(vrpc INTERFACE ${CMAKE_DL_LIBS})
    # A plugin registers with the program that loads it, and has to find it
    target_link_options(vrpc INTERFACE -rdynamic)
    message(STATUS "vrpc-hpp: Dynamic loading (DL) support ENABLED")
endif()

# Feature: Debug logging (VRPC_DEBUG)
option(VRPC_ENABLE_DEBUG_LOGGING "Enable vrpc internal debug logging" OFF)
if(VRPC_ENABLE_DEBUG_LOGGING)
    target_compile_definitions(vrpc INTERFACE VRPC_DEBUG)
    message(STATUS "vrpc-hpp: Debug logging ENABLED")
endif()

# Requirement: Threads
# Boost.Asio requires threading support to function properly on Unix systems.
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(vrpc INTERFACE Threads::Threads)


# ------------------------------------------------------------------------------
# 5. System Installation Rules
# ------------------------------------------------------------------------------
# `cmake --install .` copies the headers and a package configuration, so that
# `find_package(vrpc)` works. A project that merely contains vrpc does not want to
# install it, therefore this is on only when vrpc itself is being built.

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(VRPC_IS_TOP_LEVEL ON)
else()
    set(VRPC_IS_TOP_LEVEL OFF)
endif()
option(VRPC_INSTALL "Create install rules for vrpc-hpp" ${VRPC_IS_TOP_LEVEL})

if(VRPC_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    # Whoever uses the system's Boost does not need ours
    if(VRPC_USES_SYSTEM_BOOST)
        install(DIRECTORY include/vrpc DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
            PATTERN "boost" EXCLUDE)
    else()
        install(DIRECTORY include/vrpc DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    endif()

    set(VRPC_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/vrpc)
    install(TARGETS vrpc EXPORT vrpcTargets)
    install(EXPORT vrpcTargets
        FILE vrpcTargets.cmake
        NAMESPACE vrpc::
        DESTINATION ${VRPC_CMAKE_DIR}
    )
    configure_package_config_file(cmake/vrpcConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/vrpcConfig.cmake
        INSTALL_DESTINATION ${VRPC_CMAKE_DIR}
    )
    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/vrpcConfigVersion.cmake
        COMPATIBILITY SameMajorVersion
        ARCH_INDEPENDENT
    )
    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/vrpcConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/vrpcConfigVersion.cmake
        DESTINATION ${VRPC_CMAKE_DIR}
    )
endif()
