# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libz: zlib's compression and decompression for programs (D213), without its gz* file functions, which open files
# through POSIX's calls that the SDK does not give (D111). ZLIB_SOURCE is zlib's source tree.

cmake_minimum_required(VERSION 3.25)
project(libz LANGUAGES C)

# zconf.h includes POSIX's sys/types.h for off_t, which zlib uses only with unistd.h: DOS64's copy takes stddef.h.
# The sources are built from a copy beside it, as they include it by its name in quotes, from their own directory.
set(names adler32 compress crc32 deflate infback inffast inflate inftrees trees uncompr zutil)
set(copy "${CMAKE_CURRENT_BINARY_DIR}/source")
file(GLOB headers "${ZLIB_SOURCE}/*.h")
list(REMOVE_ITEM headers "${ZLIB_SOURCE}/zconf.h" "${ZLIB_SOURCE}/gzguts.h")
file(COPY ${headers} DESTINATION "${copy}")
set(sources "")

foreach(name ${names})
    file(COPY "${ZLIB_SOURCE}/${name}.c" DESTINATION "${copy}")
    list(APPEND sources "${copy}/${name}.c")
endforeach()

# Written only when they change, as this runs on every build of the SDK: otherwise zlib, and every program linking it,
# would be built again each time.
file(READ "${ZLIB_SOURCE}/zconf.h" zconf)
string(REPLACE "#    include <sys/types.h>      /* for off_t */" "#    include <stddef.h>" zconf "${zconf}")
file(WRITE "${copy}/zconf.h.new" "${zconf}")
configure_file("${copy}/zconf.h.new" "${copy}/zconf.h" COPYONLY)

# gzguts.h, which zutil.c includes, is for the gz* functions, and opens files with fcntl.h: its copy is empty.
file(WRITE "${copy}/gzguts.h.new" "/* DOS64: zlib's gz* functions are not built (sdk/zlib/CMakeLists.txt). */\n")
configure_file("${copy}/gzguts.h.new" "${copy}/gzguts.h" COPYONLY)

add_library(z STATIC ${sources})
set_target_properties(z PROPERTIES C_STANDARD 17)

install(TARGETS z ARCHIVE DESTINATION lib)
install(FILES "${ZLIB_SOURCE}/zlib.h" "${copy}/zconf.h" DESTINATION include)
install(FILES "${ZLIB_SOURCE}/LICENSE" DESTINATION share/licenses/zlib)