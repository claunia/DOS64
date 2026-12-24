# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Toolchain for the DOS64 target: the UEFI loader, the kernel, drivers and programs.
#
# Everything is a PE32+ image using the Microsoft x64 ABI, the same as UEFI. Code is compiled for DOS64's own triple,
# x86_64-pc-dos64, freestanding, by DOS64's clang, which cmake/Dos64Toolchain.cmake makes in DOS64_TOOLCHAIN_DIR, and
# linked with lld in its PE/COFF (GNU) mode, without the SDK's start-up code and libraries (D124). Kernel-specific
# flags, such as disabling SSE, are added per target by cmake/Dos64.cmake.

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(DOS64_TARGET_TRIPLE x86_64-pc-dos64)

# try_compile's projects get the directory from here.
if(NOT DOS64_TOOLCHAIN_DIR)
    get_filename_component(DOS64_TOOLCHAIN_DIR "${CMAKE_CURRENT_LIST_DIR}/../build/toolchain" ABSOLUTE)
endif()

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES DOS64_TOOLCHAIN_DIR)

# Not find_program(), whose answer the cache would keep after the directory changes.
set(DOS64_CLANG "${DOS64_TOOLCHAIN_DIR}/bin/clang")

if(NOT EXISTS "${DOS64_CLANG}")
    message(FATAL_ERROR "DOS64's clang is not in ${DOS64_TOOLCHAIN_DIR}: configure the target build, which makes it")
endif()
find_program(DOS64_LLVM_AR NAMES llvm-ar REQUIRED)
find_program(DOS64_LLVM_RANLIB NAMES llvm-ranlib REQUIRED)
find_program(DOS64_LLVM_OBJCOPY NAMES llvm-objcopy REQUIRED)
find_program(DOS64_LLVM_NM NAMES llvm-nm REQUIRED)

set(CMAKE_C_COMPILER "${DOS64_CLANG}")
set(CMAKE_C_COMPILER_TARGET "${DOS64_TARGET_TRIPLE}")
set(CMAKE_ASM_COMPILER "${DOS64_CLANG}")
set(CMAKE_ASM_COMPILER_TARGET "${DOS64_TARGET_TRIPLE}")
set(CMAKE_AR "${DOS64_LLVM_AR}")
set(CMAKE_RANLIB "${DOS64_LLVM_RANLIB}")
set(CMAKE_OBJCOPY "${DOS64_LLVM_OBJCOPY}")
set(CMAKE_NM "${DOS64_LLVM_NM}")

# There is no C library or startup code to link a test program against.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# Freestanding: clang's own headers only, not the SDK's sysroot. With debugging information in every configuration,
# which staging splits from the files the images get into the symbol tree (D379).
set(DOS64_COMMON_FLAGS
    "-ffreestanding -nostdlibinc -fno-stack-protector -fshort-wchar -mno-red-zone -mno-stack-arg-probe -g")
set(CMAKE_C_FLAGS_INIT "${DOS64_COMMON_FLAGS}")
set(CMAKE_ASM_FLAGS_INIT "${DOS64_COMMON_FLAGS}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-nostdlib -fuse-ld=lld")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-nostdlib -fuse-ld=lld")

# Never pick up host libraries or headers.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)