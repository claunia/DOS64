# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# CMake toolchain file for programs built with the DOS64 SDK.
#
# Use it with -DCMAKE_TOOLCHAIN_FILE=<sdk>/cmake/dos64-toolchain.cmake. Programs are PE32+ images for the
# x86_64-w64-windows-gnu target, compiled against the DOS64 sysroot rather than any Windows library: the Windows macros
# the compiler predefines are taken away, __DOS64__ is defined, and wchar_t is 32 bits wide. DOS64_SYSROOT names the
# sysroot; by default it is the sysroot directory next to this file's directory, as the SDK installs it. Set
# DOS64_SDK_BOOTSTRAP while building the sysroot's own runtimes, when there is no C library to link test programs with
# yet.

# LLVM's runtimes only build for Windows, Unix or generic platforms, and are static libraries, so they get the generic
# one; everything else gets the DOS64 platform.
if(DOS64_SDK_BOOTSTRAP)
    set(CMAKE_SYSTEM_NAME Generic)
else()
    set(CMAKE_SYSTEM_NAME DOS64)
endif()

set(CMAKE_SYSTEM_PROCESSOR x86_64)

# Platform/DOS64.cmake: suffixes, DLLs and import libraries, and how programs are linked.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")

if(NOT DOS64_SYSROOT)
    get_filename_component(DOS64_SYSROOT "${CMAKE_CURRENT_LIST_DIR}/../sysroot" ABSOLUTE)
endif()

set(DOS64_SYSROOT "${DOS64_SYSROOT}" CACHE PATH "The DOS64 sysroot: include and lib")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES DOS64_SYSROOT DOS64_SDK_BOOTSTRAP DOS64_KEEP_WINDOWS_MACROS)

set(DOS64_TARGET_TRIPLE x86_64-w64-windows-gnu)

find_program(DOS64_CLANG NAMES clang REQUIRED)
find_program(DOS64_CLANGXX NAMES clang++ REQUIRED)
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

# Not Windows: no Windows macros, and the C library's own headers only, with the compiler's builtin ones after them.
set(DOS64_UNDEFINE _WIN32 _WIN64 WIN32 WIN64 __WIN32 __WIN32__ __WIN64 __WIN64__ __WINNT __WINNT__ WINNT __MINGW32__
                   __MINGW64__ __MSVCRT__)
list(TRANSFORM DOS64_UNDEFINE PREPEND "-U")
list(JOIN DOS64_UNDEFINE " " DOS64_UNDEFINE)

# compiler-rt's builtins are support routines for the object format, which is Windows' own: they keep the macros.
if(DOS64_KEEP_WINDOWS_MACROS)
    set(DOS64_UNDEFINE "")
endif()

# Exceptions unwind with DWARF tables (.eh_frame), which libunwind reads, rather than Windows' SEH, which needs Windows.
set(DOS64_COMMON_FLAGS
    "--target=${DOS64_TARGET_TRIPLE} -D__DOS64__=1 ${DOS64_UNDEFINE} -fno-short-wchar -fdwarf-exceptions -nostdlibinc")
set(CMAKE_C_FLAGS_INIT "${DOS64_COMMON_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${DOS64_COMMON_FLAGS}")
set(CMAKE_ASM_FLAGS_INIT "${DOS64_COMMON_FLAGS}")

set(CMAKE_C_STANDARD_INCLUDE_DIRECTORIES "${DOS64_SYSROOT}/include")
# The SDK's own runtimes build without the installed libc++ headers: rebuilding libc++ over them, its wrappers would
# hand over to the installed ones, whose include guards are the same, and never reach the C library's headers.
if(DOS64_SDK_BOOTSTRAP)
    set(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES "${DOS64_SYSROOT}/include")
else()
    set(CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES "${DOS64_SYSROOT}/include/c++/v1" "${DOS64_SYSROOT}/include")
endif()
set(CMAKE_ASM_STANDARD_INCLUDE_DIRECTORIES "${DOS64_SYSROOT}/include")

set(DOS64_LINK_FLAGS "-nostdlib -fuse-ld=lld -L${DOS64_SYSROOT}/lib -Wl,--subsystem,console -Wl,--dynamicbase")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${DOS64_LINK_FLAGS}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${DOS64_LINK_FLAGS}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${DOS64_LINK_FLAGS}")

if(DOS64_SDK_BOOTSTRAP)
    # Building the runtimes themselves: there is nothing to link a test program with yet.
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
else()
    # Programs and DLLs get the runtime libraries from the platform's link rules; drivers do not.
    set(DOS64_C_LIBRARIES "-lc -lm -ldos64 -lclang_rt.builtins-x86_64")
    set(DOS64_CXX_LIBRARIES "-lc++ -lc++abi -lunwind ${DOS64_C_LIBRARIES}")
endif()

set(CMAKE_FIND_ROOT_PATH "${DOS64_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)