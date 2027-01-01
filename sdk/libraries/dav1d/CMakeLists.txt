# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libdav1d, dav1d's AV1 decoder, and its command-line program, DAV1D.EXE, from a copy of third_party/dav1d with DOS64's
# patch, which DAV1D_SOURCE names. Upstream builds with Meson, and the SDK builds with CMake: this has what dav1d's
# meson.build files list for x86-64, with config.h and config.asm beside this file, and the package files that
# find_package() and pkg-config read.

cmake_minimum_required(VERSION 3.25)
project(dav1d VERSION 1.6.0 LANGUAGES C)

set(CMAKE_ASM_NASM_COMPILER "${DOS64_SDK_NASM}")
set(CMAKE_ASM_NASM_OBJECT_FORMAT win64)
enable_language(ASM_NASM)

set(C_SOURCES
    cdf cpu ctx data decode dequant_tables getbits intra_edge itx_1d lf_mask lib log mem msac obu pal picture qm ref
    refmvs scan tables thread_task warpmv wedge x86/cpu)
set(TEMPLATES
    cdef_apply cdef fg_apply filmgrain ipred_prepare ipred itx lf_apply loopfilter looprestoration lr_apply mc recon)
set(ASM_SOURCES
    cpuid lf_mask msac pal refmvs itx_avx512 cdef_avx512 filmgrain_avx512 ipred_avx512 loopfilter_avx512
    looprestoration_avx512 mc_avx512 cdef16_avx512 filmgrain16_avx512 ipred16_avx512 itx16_avx512 loopfilter16_avx512
    looprestoration16_avx512 mc16_avx512 itx_avx2 cdef_avx2 filmgrain_avx2 ipred_avx2 loopfilter_avx2
    looprestoration_avx2 mc_avx2 cdef16_avx2 filmgrain16_avx2 ipred16_avx2 itx16_avx2 loopfilter16_avx2
    looprestoration16_avx2 mc16_avx2 itx_sse cdef_sse filmgrain_sse ipred_sse loopfilter_sse looprestoration_sse mc_sse
    cdef16_sse filmgrain16_sse ipred16_sse itx16_sse loopfilter16_sse looprestoration16_sse mc16_sse)

list(TRANSFORM C_SOURCES PREPEND "${DAV1D_SOURCE}/src/")
list(TRANSFORM C_SOURCES APPEND .c)
list(TRANSFORM ASM_SOURCES PREPEND "${DAV1D_SOURCE}/src/x86/")
list(TRANSFORM ASM_SOURCES APPEND .asm)

set(INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}" "${DAV1D_SOURCE}" "${DAV1D_SOURCE}/include"
             "${DAV1D_SOURCE}/include/dav1d")

# What is built once for 8-bit pictures and once for those of 10 and 12 bits.
set(objects "")

foreach(depth 8 16)
    set(sources "")

    foreach(template IN LISTS TEMPLATES)
        list(APPEND sources "${DAV1D_SOURCE}/src/${template}_tmpl.c")
    endforeach()

    add_library(depth${depth} OBJECT ${sources})
    target_compile_definitions(depth${depth} PRIVATE BITDEPTH=${depth})
    target_include_directories(depth${depth} PRIVATE ${INCLUDES})
    list(APPEND objects $<TARGET_OBJECTS:depth${depth}>)
endforeach()

add_library(dav1d STATIC ${C_SOURCES} ${ASM_SOURCES} ${objects})
target_include_directories(dav1d PRIVATE ${INCLUDES} PUBLIC "$<INSTALL_INTERFACE:include>")
set_source_files_properties(${ASM_SOURCES} PROPERTIES INCLUDE_DIRECTORIES
                            "${CMAKE_CURRENT_SOURCE_DIR}/;${DAV1D_SOURCE}/src/")

set(TOOL dav1d dav1d_cli_parse input/annexb input/input input/ivf input/section5 output/md5 output/null output/output
    output/y4m2 output/yuv compat/getopt)
list(TRANSFORM TOOL PREPEND "${DAV1D_SOURCE}/tools/")
list(TRANSFORM TOOL APPEND .c)
add_executable(dav1d-tool ${TOOL})
target_include_directories(dav1d-tool PRIVATE ${INCLUDES} "${DAV1D_SOURCE}/tools" "${DAV1D_SOURCE}/include/compat")
target_link_libraries(dav1d-tool PRIVATE dav1d)
set_target_properties(dav1d-tool PROPERTIES OUTPUT_NAME dav1d SUFFIX .exe)

foreach(target dav1d depth8 depth16 dav1d-tool)
    set_target_properties(${target} PROPERTIES C_STANDARD 11)
    target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:C>:-ffast-math -Wundef>)
endforeach()

install(TARGETS dav1d EXPORT dav1d-targets ARCHIVE DESTINATION lib)
install(TARGETS dav1d-tool RUNTIME DESTINATION bin)
set(headers common data dav1d headers picture version)
list(TRANSFORM headers PREPEND "${DAV1D_SOURCE}/include/dav1d/")
list(TRANSFORM headers APPEND .h)
install(FILES ${headers} DESTINATION include/dav1d)

# dav1d has no CMake package of its own.
include(CMakePackageConfigHelpers)
write_basic_package_version_file(dav1d-config-version.cmake COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/dav1d-config.cmake"
     "include(\"\${CMAKE_CURRENT_LIST_DIR}/dav1d-targets.cmake\")\n")
install(EXPORT dav1d-targets NAMESPACE dav1d:: DESTINATION lib/cmake/dav1d)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/dav1d-config.cmake" "${CMAKE_CURRENT_BINARY_DIR}/dav1d-config-version.cmake"
        DESTINATION lib/cmake/dav1d)

file(CONFIGURE OUTPUT dav1d.pc CONTENT "prefix=${CMAKE_INSTALL_PREFIX}
libdir=\${prefix}/lib
includedir=\${prefix}/include

Name: libdav1d
Description: AV1 decoding library
Version: @PROJECT_VERSION@
Libs: -L\${libdir} -ldav1d
Cflags: -I\${includedir}
" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/dav1d.pc" DESTINATION lib/pkgconfig)