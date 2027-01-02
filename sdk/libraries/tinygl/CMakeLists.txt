# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# TinyGL's library as a package of the SDK: upstream builds it with Makefiles, and this project builds what its
# src/Makefile does, without the drivers of other systems, with DOS64's.

cmake_minimum_required(VERSION 3.25)
project(tinygl VERSION 0.4.1 LANGUAGES C)

# The copy of the release with DOS64's patch that sdk/libraries made.
if(NOT TINYGL_SOURCE)
    message(FATAL_ERROR "TINYGL_SOURCE is not set")
endif()

set(sources api list vertex init matrix texture misc clear light clip select get error zbuffer zline zdither ztriangle
    zmath image_util oscontext msghandling arrays specbuf memory dos64)
list(TRANSFORM sources PREPEND "${TINYGL_SOURCE}/src/")
list(TRANSFORM sources APPEND ".c")

add_library(TinyGL STATIC ${sources})
target_include_directories(TinyGL PUBLIC "$<BUILD_INTERFACE:${TINYGL_SOURCE}/include>"
                           "$<INSTALL_INTERFACE:include>")
target_compile_options(TinyGL PRIVATE -Wall)
# As upstream's Makefile does.
set_source_files_properties("${TINYGL_SOURCE}/src/ztriangle.c" PROPERTIES COMPILE_OPTIONS -Wno-uninitialized)
target_link_libraries(TinyGL PUBLIC m)
set_target_properties(TinyGL PROPERTIES C_STANDARD 17)

install(TARGETS TinyGL EXPORT TinyGLTargets ARCHIVE DESTINATION lib)
install(FILES "${TINYGL_SOURCE}/include/GL/gl.h" "${TINYGL_SOURCE}/include/GL/oscontext.h"
        "${TINYGL_SOURCE}/include/GL/dos64gl.h" DESTINATION include/GL)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(TinyGLConfigVersion.cmake COMPATIBILITY SameMinorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/TinyGLConfig.cmake"
     "include(\"\${CMAKE_CURRENT_LIST_DIR}/TinyGLTargets.cmake\")\n")
install(EXPORT TinyGLTargets NAMESPACE TinyGL:: FILE TinyGLTargets.cmake DESTINATION lib/cmake/TinyGL)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/TinyGLConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/TinyGLConfigVersion.cmake"
        DESTINATION lib/cmake/TinyGL)