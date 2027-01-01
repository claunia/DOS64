# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# giflib 6.1.3's library, from third_party/giflib, with DOS64's patch. CMake's FindGIF finds it. Upstream's Makefile is
# not used: it builds shared libraries and programs with GCC's options.

cmake_minimum_required(VERSION 3.25)
project(giflib VERSION 6.1.3 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(sources dgif_lib egif_lib gifalloc gif_err gif_font gif_hash openbsd-reallocarray quantize)
list(TRANSFORM sources APPEND ".c")

set(SOURCE "${DOS64_ROOT}/third_party/giflib")
set(DIRECTORIES ${sources} gif_lib.h gif_lib_private.h gif_hash.h)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB gif_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${gif_patches})

list(TRANSFORM sources PREPEND "${DESTINATION}/")

add_library(gif STATIC ${sources})
target_include_directories(gif PUBLIC "$<BUILD_INTERFACE:${DESTINATION}>")
target_compile_options(gif PRIVATE -Wall)
set_target_properties(gif PROPERTIES C_STANDARD 17)

install(TARGETS gif ARCHIVE DESTINATION lib)
install(FILES "${DESTINATION}/gif_lib.h" DESTINATION include)