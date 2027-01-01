# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libbz2: bzip2 1.0.8's library, from third_party/bzip2, with DOS64's patches, and bzip2recover, which saves the whole
# blocks of a damaged file; BZIP2.EXE is DOS64's own, in \DOS64. CMake's FindBZip2 finds the library.

cmake_minimum_required(VERSION 3.25)
project(libbz2 VERSION 1.0.8 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/bzip2")
set(DIRECTORIES blocksort.c bzip2recover.c bzlib.c bzlib.h bzlib_private.h compress.c crctable.c decompress.c huffman.c
    randtable.c)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB bz2_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${bz2_patches})

set(sources blocksort bzlib compress crctable decompress huffman randtable)
list(TRANSFORM sources PREPEND "${DESTINATION}/")
list(TRANSFORM sources APPEND ".c")

add_library(bz2 STATIC ${sources})
target_compile_options(bz2 PRIVATE -w)
set_target_properties(bz2 PROPERTIES C_STANDARD 17)

add_executable(bzip2recover "${DESTINATION}/bzip2recover.c")
target_compile_options(bzip2recover PRIVATE -w)
set_target_properties(bzip2recover PROPERTIES OUTPUT_NAME BZIP2RECOVER SUFFIX ".EXE" C_STANDARD 17)

install(TARGETS bz2 ARCHIVE DESTINATION lib)
install(TARGETS bzip2recover RUNTIME DESTINATION bin)
install(FILES "${DESTINATION}/bzlib.h" DESTINATION include)