cmake_minimum_required(VERSION 3.24)

# Boost is found through the configuration files it installs.
if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()

project(kobold VERSION 0.3.0 LANGUAGES C CXX)

# Minimum version, kept in sync with SPEC-INSTALL.md §3.
set(KEPUBIFY_MIN_VERSION "4.0")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# Programs of the build tree find the catalogs compiled beside them (SPEC-I18N.md §6).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

include(GNUInstallDirs)
include(CTest)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

find_package(PkgConfig REQUIRED)
find_package(Kepubify ${KEPUBIFY_MIN_VERSION})
if(NOT Kepubify_FOUND)
    message(STATUS "kepubify is needed to sync EPUB books; the test that runs it is skipped.")
endif()

# The warnings every target of the repository is built with.
add_library(kobold-warnings INTERFACE)
target_compile_options(kobold-warnings INTERFACE
    $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:GNU,Clang>>:-Wall;-Wextra;-Wpedantic>
    $<$<AND:$<COMPILE_LANGUAGE:C>,$<C_COMPILER_ID:GNU,Clang>>:-Wall;-Wextra>
    $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CXX_COMPILER_ID:MSVC>>:/W4;/utf-8>
)

configure_file(cmake/kobold_version.h.in kobold_version.h)

add_subdirectory(src)
add_subdirectory(po)
add_subdirectory(data)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
