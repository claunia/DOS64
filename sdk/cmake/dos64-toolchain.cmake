# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# CMake toolchain file for programs built with the DOS64 SDK.
#
# Use it with -DCMAKE_TOOLCHAIN_FILE=<sdk>/cmake/dos64-toolchain.cmake. Programs are PE32+ images for DOS64's own
# target, x86_64-pc-dos64 (D123), built by the SDK's clang and lld, which know it: they compile against the DOS64
# sysroot and link with its start-up code and libraries. DOS64_SDK_BIN names the directory of the SDK's clang and lld;
# by default it is the bin directory next to this file's directory, as the SDK installs it. DOS64_SYSROOT names the
# sysroot; by default it is the sysroot directory there. DOS64_SDK_NASM names the SDK's NASM, for programs in assembly
# (the ASM_NASM language, D265); by default it is nasm in DOS64_SDK_BIN. Set DOS64_SDK_BOOTSTRAP while building the
# sysroot's own runtimes, when there is no C library to link test programs with yet.

# LLVM's runtimes only build for Windows, Unix or generic platforms, and are static libraries, so they get the generic
# one; everything else gets the DOS64 platform.
if(DOS64_SDK_BOOTSTRAP)
    set(CMAKE_SYSTEM_NAME Generic)
else()
    set(CMAKE_SYSTEM_NAME DOS64)
endif()

set(CMAKE_SYSTEM_PROCESSOR x86_64)

# Platform/DOS64.cmake: suffixes, DLLs and import libraries, and how drivers are linked.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")

if(NOT DOS64_SDK_BIN)
    get_filename_component(DOS64_SDK_BIN "${CMAKE_CURRENT_LIST_DIR}/../bin" ABSOLUTE)
endif()

if(NOT DOS64_SYSROOT)
    get_filename_component(DOS64_SYSROOT "${CMAKE_CURRENT_LIST_DIR}/../sysroot" ABSOLUTE)
endif()

set(DOS64_SDK_BIN "${DOS64_SDK_BIN}" CACHE PATH "The DOS64 SDK's clang and lld")
set(DOS64_SYSROOT "${DOS64_SYSROOT}" CACHE PATH "The DOS64 sysroot: include and lib")

if(NOT DOS64_SDK_NASM)
    set(DOS64_SDK_NASM "${DOS64_SDK_BIN}/nasm")
endif()

set(DOS64_SDK_NASM "${DOS64_SDK_NASM}" CACHE FILEPATH "The DOS64 SDK's NASM")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES DOS64_SDK_BIN DOS64_SYSROOT DOS64_SDK_NASM DOS64_SDK_BOOTSTRAP)

set(DOS64_TARGET_TRIPLE x86_64-pc-dos64)

# The SDK's clang; the binary tools work on any COFF file, so the system's serve as well as LLVM's.
# Not find_program(), whose answer the cache would keep after DOS64_SDK_BIN changes.
set(DOS64_CLANG "${DOS64_SDK_BIN}/clang")
set(DOS64_CLANGXX "${DOS64_SDK_BIN}/clang++")

if(NOT EXISTS "${DOS64_CLANG}" OR NOT EXISTS "${DOS64_CLANGXX}")
    message(FATAL_ERROR "The DOS64 SDK's clang is not in ${DOS64_SDK_BIN}")
endif()
find_program(DOS64_LLVM_AR NAMES llvm-ar REQUIRED)
find_program(DOS64_LLVM_RANLIB NAMES llvm-ranlib REQUIRED)
find_program(DOS64_LLVM_NM NAMES llvm-nm REQUIRED)
find_program(DOS64_LLVM_OBJCOPY NAMES llvm-objcopy REQUIRED)
find_program(DOS64_LLVM_RC NAMES llvm-rc)

foreach(lang C CXX ASM)
    set(CMAKE_${lang}_COMPILER_TARGET "${DOS64_TARGET_TRIPLE}")
endforeach()

set(CMAKE_C_COMPILER "${DOS64_CLANG}")
set(CMAKE_CXX_COMPILER "${DOS64_CLANGXX}")
set(CMAKE_ASM_COMPILER "${DOS64_CLANG}")
set(CMAKE_AR "${DOS64_LLVM_AR}")
set(CMAKE_RANLIB "${DOS64_LLVM_RANLIB}")
set(CMAKE_NM "${DOS64_LLVM_NM}")
set(CMAKE_OBJCOPY "${DOS64_LLVM_OBJCOPY}")

if(DOS64_LLVM_RC)
    set(CMAKE_RC_COMPILER "${DOS64_LLVM_RC}")
endif()

# NASM assembles COFF objects for Win64's PE32+, which DOS64's programs are, and finds dos64/dos64.inc in the sysroot.
if(EXISTS "${DOS64_SDK_NASM}")
    set(CMAKE_ASM_NASM_COMPILER "${DOS64_SDK_NASM}")
endif()

set(CMAKE_ASM_NASM_OBJECT_FORMAT win64)
set(CMAKE_ASM_NASM_FLAGS_INIT "-I${DOS64_SYSROOT}/include/")

# clang takes the sysroot's headers, libc++'s first in C++, and links programs with its start-up code and libraries.
set(CMAKE_SYSROOT "${DOS64_SYSROOT}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "-fuse-ld=lld")

if(DOS64_SDK_BOOTSTRAP)
    # Building the runtimes themselves: there is nothing to link a test program with yet, and libc++ builds without
    # the installed libc++ headers: rebuilding libc++ over them, its wrappers would hand over to the installed ones,
    # whose include guards are the same, and never reach the C library's headers.
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
    set(CMAKE_CXX_FLAGS_INIT "-nostdinc++")

    # LLVM libc compiles with -nostdlibinc, which drops the sysroot's headers, DOS64's own among them.
    foreach(lang C CXX ASM)
        set(CMAKE_${lang}_STANDARD_INCLUDE_DIRECTORIES "${DOS64_SYSROOT}/include")
    endforeach()
endif()

set(CMAKE_FIND_ROOT_PATH "${DOS64_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# pkg-config, which the roots above do not confine, searches the sysroot's files alone: the host's name its libraries.
set(ENV{PKG_CONFIG_LIBDIR} "${DOS64_SYSROOT}/lib/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")