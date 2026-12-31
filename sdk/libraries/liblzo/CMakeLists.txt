# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# liblzo2: LZO 2.10, from third_party/lzo, unmodified. Its own build also installs its examples, so that this one makes
# only the library, with config.h beside this file, and the package files that find_package() and pkg-config read.

cmake_minimum_required(VERSION 3.25)
project(liblzo VERSION 2.10 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/lzo")
file(GLOB sources CONFIGURE_DEPENDS "${SOURCE}/src/*.c")

add_library(lzo2 STATIC ${sources})
target_compile_definitions(lzo2 PRIVATE LZO_HAVE_CONFIG_H=1)
target_include_directories(lzo2 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${SOURCE}"
                           PUBLIC "$<BUILD_INTERFACE:${SOURCE}/include>" "$<INSTALL_INTERFACE:include>")
target_compile_options(lzo2 PRIVATE -Wall)
set_target_properties(lzo2 PROPERTIES C_STANDARD 17)

install(TARGETS lzo2 EXPORT lzo2-targets ARCHIVE DESTINATION lib)
install(DIRECTORY "${SOURCE}/include/lzo" DESTINATION include)

# LZO has no CMake package of its own.
include(CMakePackageConfigHelpers)
write_basic_package_version_file(lzo2-config-version.cmake COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/lzo2-config.cmake"
     "include(\"\${CMAKE_CURRENT_LIST_DIR}/lzo2-targets.cmake\")\n")
install(EXPORT lzo2-targets NAMESPACE lzo2:: DESTINATION lib/cmake/lzo2)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/lzo2-config.cmake" "${CMAKE_CURRENT_BINARY_DIR}/lzo2-config-version.cmake"
        DESTINATION lib/cmake/lzo2)

set(CMAKE_INSTALL_FULL_BINDIR "${CMAKE_INSTALL_PREFIX}")
set(CMAKE_INSTALL_FULL_INCLUDEDIR "${CMAKE_INSTALL_PREFIX}/include")
set(CMAKE_INSTALL_FULL_LIBDIR "${CMAKE_INSTALL_PREFIX}/lib")
configure_file("${SOURCE}/lzo2.pc.cmakein" lzo2.pc @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/lzo2.pc" DESTINATION lib/pkgconfig)