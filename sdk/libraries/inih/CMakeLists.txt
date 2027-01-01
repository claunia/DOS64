# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# inih r63's libraries, from third_party/inih, unmodified: inih, in C, and INIReader, its C++ class, both with inih's
# default options. Its own build is Meson's, so that this one makes the libraries, and the package files that
# find_package() and pkg-config read.

cmake_minimum_required(VERSION 3.25)
project(inih VERSION 63 LANGUAGES C CXX)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/inih")

add_library(inih STATIC "${SOURCE}/ini.c")
target_include_directories(inih PUBLIC "$<BUILD_INTERFACE:${SOURCE}>" "$<INSTALL_INTERFACE:include>")
set_target_properties(inih PROPERTIES C_STANDARD 17)

add_library(INIReader STATIC "${SOURCE}/cpp/INIReader.cpp")
target_include_directories(INIReader PUBLIC "$<BUILD_INTERFACE:${SOURCE}/cpp>" "$<INSTALL_INTERFACE:include>")
target_link_libraries(INIReader PUBLIC inih)
set_target_properties(INIReader PROPERTIES CXX_STANDARD 17)

foreach(library inih INIReader)
    target_compile_options(${library} PRIVATE -Wall)
endforeach()

install(TARGETS inih INIReader EXPORT inih-targets ARCHIVE DESTINATION lib)
install(FILES "${SOURCE}/ini.h" "${SOURCE}/cpp/INIReader.h" DESTINATION include)

# inih has no CMake package of its own.
include(CMakePackageConfigHelpers)
write_basic_package_version_file(inih-config-version.cmake COMPATIBILITY AnyNewerVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/inih-config.cmake"
     "include(\"\${CMAKE_CURRENT_LIST_DIR}/inih-targets.cmake\")\n")
install(EXPORT inih-targets NAMESPACE inih:: DESTINATION lib/cmake/inih)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/inih-config.cmake" "${CMAKE_CURRENT_BINARY_DIR}/inih-config-version.cmake"
        DESTINATION lib/cmake/inih)

# The pkg-config files that Meson would write, by its names.
foreach(library "inih|simple .INI file parser|" "INIReader|simple .INI file parser for C++|inih")
    string(REPLACE "|" ";" library "${library}")
    list(GET library 0 name)
    list(GET library 1 description)
    list(GET library 2 requires)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${name}.pc"
         "prefix=${CMAKE_INSTALL_PREFIX}\nincludedir=\${prefix}/include\nlibdir=\${prefix}/lib\n\n"
         "Name: ${name}\nDescription: ${description}\nVersion: ${PROJECT_VERSION}\nRequires: ${requires}\n"
         "Libs: -L\${libdir} -l${name}\nCflags: -I\${includedir}\n")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${name}.pc" DESTINATION lib/pkgconfig)
endforeach()