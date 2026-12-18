# SPDX-License-Identifier: BSD-2-Clause
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the 2-clause BSD license, as NASM is; see third_party/nasm/LICENSE.
#
# Builds NASM.EXE and NDISASM.EXE, the Netwide Assembler and its disassembler, with the DOS64 SDK: the release in
# third_party/nasm with DOS64's configuration and patches (D118).

cmake_minimum_required(VERSION 3.25)
project(nasm LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/nasm")
set(DIRECTORIES asm autoconf common config disasm include macros nasmlib output stdlib x86 zlib version.h)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/nasm")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB nasm_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${nasm_patches} "${SOURCE}/UPSTREAM.md")

# The libraries of NASM's own makefiles (Mkfiles/msvc.mak): what both programs share, the assembler's and the
# disassembler's.
set(common_sources
    zlib/adler32 zlib/crc32 zlib/infback zlib/inffast zlib/inflate zlib/inftrees zlib/zutil
    stdlib/snprintf stdlib/vsnprintf stdlib/strlcpy stdlib/strnlen
    nasmlib/ver nasmlib/alloc nasmlib/asprintf nasmlib/crc32b nasmlib/crc64 nasmlib/md5c nasmlib/string
    nasmlib/nctype nasmlib/file nasmlib/fileio nasmlib/mmap nasmlib/realpath nasmlib/path nasmlib/ilog2
    nasmlib/numstr nasmlib/rlimit nasmlib/zerobuf nasmlib/bsi nasmlib/rbtree nasmlib/hashtbl nasmlib/raa nasmlib/saa
    nasmlib/strlist nasmlib/perfhash nasmlib/badenum nasmlib/readnum
    common/common common/errstubs
    x86/insnsa x86/insnsb x86/insnsn x86/regs x86/regvals x86/regflags x86/iflag)
set(assembler_sources
    asm/error asm/floats asm/directiv asm/pragma asm/assemble asm/labels asm/parser asm/preproc asm/quote
    asm/listing asm/eval asm/exprlib asm/exprdump asm/stdscan asm/getbool asm/strfunc asm/segalloc asm/rdstrnum
    asm/srcfile asm/directbl asm/pptok asm/tokhash asm/uncompress macros/macros asm/warnings
    output/outform output/outlib output/nulldbg output/nullout output/outbin output/outaout output/outcoff
    output/outelf output/outobj output/outas86 output/outdbg output/outieee output/outmacho output/codeview)
set(disassembler_sources disasm/disasm disasm/sync disasm/prefix disasm/diserror x86/insnsd x86/regdis)

foreach(list common_sources assembler_sources disassembler_sources)
    list(TRANSFORM ${list} PREPEND "${DESTINATION}/")
    list(TRANSFORM ${list} APPEND ".c")
endforeach()

add_library(nasm-common STATIC ${common_sources})
add_library(nasm-assembler STATIC ${assembler_sources})
add_library(nasm-disassembler STATIC ${disassembler_sources})

# DOS64's configuration comes before the release's directories, where NASM looks for config/config.h.
foreach(target nasm-common nasm-assembler nasm-disassembler)
    target_include_directories(${target} PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}" "${DESTINATION}" "${DESTINATION}/include" "${DESTINATION}/x86"
        "${DESTINATION}/asm" "${DESTINATION}/disasm" "${DESTINATION}/output" "${DESTINATION}/zlib")
    target_compile_definitions(${target} PUBLIC HAVE_CONFIG_H)
    set_target_properties(${target} PROPERTIES C_STANDARD 17)
endforeach()

add_executable(nasm "${DESTINATION}/asm/nasm.c")
target_link_libraries(nasm PRIVATE nasm-assembler nasm-common)
set_target_properties(nasm PROPERTIES OUTPUT_NAME NASM SUFFIX ".EXE" C_STANDARD 17)

add_executable(ndisasm "${DESTINATION}/disasm/ndisasm.c")
target_link_libraries(ndisasm PRIVATE nasm-disassembler nasm-common)
set_target_properties(ndisasm PROPERTIES OUTPUT_NAME NDISASM SUFFIX ".EXE" C_STANDARD 17)