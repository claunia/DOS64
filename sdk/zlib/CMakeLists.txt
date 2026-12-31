# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libz: zlib 1.3.2, from third_party/zlib, with DOS64's patch, for programs (D213), its gz functions among it (D535).

cmake_minimum_required(VERSION 3.25)
project(libz LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/zlib")
set(names adler32 compress crc32 deflate gzclose gzlib gzread gzwrite infback inffast inflate inftrees trees uncompr
          zutil)
file(GLOB DIRECTORIES RELATIVE "${SOURCE}" "${SOURCE}/*.h")
list(TRANSFORM names APPEND ".c" OUTPUT_VARIABLE sources)
list(APPEND DIRECTORIES ${sources})
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB z_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${z_patches})
list(TRANSFORM sources PREPEND "${DESTINATION}/")

add_library(z STATIC ${sources})
set_target_properties(z PROPERTIES C_STANDARD 17)

install(TARGETS z ARCHIVE DESTINATION lib)
install(FILES "${DESTINATION}/zlib.h" "${DESTINATION}/zconf.h" DESTINATION include)

# For the projects that look for zlib with pkg-config, and the libraries whose own files name it. The SDK is used where it
# is copied to, on DOS64 in \DEV, so that it names it by where the file is.
function(write_pkgconfig)
    set(CMAKE_INSTALL_PREFIX "\${pcfiledir}/../..")
    set(CMAKE_INSTALL_LIBDIR lib)
    set(CMAKE_INSTALL_INCLUDEDIR include)
    set(zlib_VERSION 1.3.2)
    configure_file("${SOURCE}/zlib.pc.cmakein" "${CMAKE_CURRENT_BINARY_DIR}/zlib.pc" @ONLY)
endfunction()

write_pkgconfig()
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/zlib.pc" DESTINATION lib/pkgconfig)

install(FILES "${SOURCE}/LICENSE" DESTINATION share/licenses/zlib)