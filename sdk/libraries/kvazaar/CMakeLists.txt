# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# kvazaar, an HEVC encoder, and its command-line program, KVAZAAR.EXE, from a copy of third_party/kvazaar with DOS64's
# patch, which KVAZAAR_SOURCE names. Upstream's CMake project writes what it generates, and the program, into its
# sources: this has the same files, and the package files that find_package() and pkg-config read.

cmake_minimum_required(VERSION 3.25)
project(kvazaar VERSION 2.3.2 LANGUAGES C)

file(GLOB sources "${KVAZAAR_SOURCE}/src/*.c")
file(GLOB_RECURSE strategies "${KVAZAAR_SOURCE}/src/strategies/*.c")
set(program encmain.c cli.c yuv_io.c)
list(TRANSFORM program PREPEND "${KVAZAAR_SOURCE}/src/")
list(REMOVE_ITEM sources ${program})

set(avx2 ${strategies})
list(FILTER avx2 INCLUDE REGEX "/strategies/avx2/")
set(sse41 ${strategies})
list(FILTER sse41 INCLUDE REGEX "/strategies/sse41/")
set_source_files_properties(${avx2} PROPERTIES COMPILE_OPTIONS "-mavx2;-mbmi;-mpopcnt;-mlzcnt;-mbmi2")
set_source_files_properties(${sse41} PROPERTIES COMPILE_OPTIONS -msse4.1)

# What src/version.h.in has upstream, without the date of the build.
set(KVZ_COMPILER_STRING Clang)
set(CMAKE_BUILD_DATE "")
configure_file("${KVAZAAR_SOURCE}/src/version.h.in" include/version.h @ONLY)

# kvazaar has a threads.h of its own, which must not stand for ISO C's: its directories are searched for what is
# included in quotes, and after the system's for the rest.
set(includes "SHELL:-iquote ${CMAKE_CURRENT_BINARY_DIR}/include")

foreach(directory src src/extras src/strategies)
    list(APPEND includes "SHELL:-iquote ${KVAZAAR_SOURCE}/${directory}"
                         "SHELL:-idirafter ${KVAZAAR_SOURCE}/${directory}")
endforeach()

add_library(kvazaar STATIC ${sources} ${strategies} "${KVAZAAR_SOURCE}/src/extras/libmd5.c")
target_compile_options(kvazaar PRIVATE ${includes})
target_include_directories(kvazaar PUBLIC "$<INSTALL_INTERFACE:include>")
target_compile_definitions(kvazaar PUBLIC KVZ_STATIC_LIB PRIVATE CMAKE_BUILD)
target_link_libraries(kvazaar PUBLIC m)

add_executable(kvazaar-bin ${program} "${KVAZAAR_SOURCE}/src/extras/getopt.c")
target_compile_options(kvazaar-bin PRIVATE ${includes})
target_compile_definitions(kvazaar-bin PRIVATE CMAKE_BUILD)
target_link_libraries(kvazaar-bin PRIVATE kvazaar)
set_target_properties(kvazaar-bin PROPERTIES OUTPUT_NAME kvazaar SUFFIX .exe)

# The getopt it carries declares its functions as old C did.
set_source_files_properties("${KVAZAAR_SOURCE}/src/extras/getopt.c" PROPERTIES COMPILE_OPTIONS
                            -Wno-deprecated-non-prototype)

set_target_properties(kvazaar kvazaar-bin PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)

install(TARGETS kvazaar EXPORT kvazaar-targets ARCHIVE DESTINATION lib)
install(TARGETS kvazaar-bin RUNTIME DESTINATION bin)
install(FILES "${KVAZAAR_SOURCE}/src/kvazaar.h" DESTINATION include)

# kvazaar has no CMake package of its own.
include(CMakePackageConfigHelpers)
write_basic_package_version_file(kvazaar-config-version.cmake COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/kvazaar-config.cmake"
     "include(\"\${CMAKE_CURRENT_LIST_DIR}/kvazaar-targets.cmake\")\n")
install(EXPORT kvazaar-targets NAMESPACE kvazaar:: DESTINATION lib/cmake/kvazaar)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/kvazaar-config.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/kvazaar-config-version.cmake" DESTINATION lib/cmake/kvazaar)

file(CONFIGURE OUTPUT kvazaar.pc CONTENT "prefix=${CMAKE_INSTALL_PREFIX}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: libkvazaar
Description: HEVC encoding library
Version: @PROJECT_VERSION@
Libs: -L\${libdir} -lkvazaar
Libs.private: -lm
Cflags: -I\${includedir} -DKVZ_STATIC_LIB
" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/kvazaar.pc" DESTINATION lib/pkgconfig)
