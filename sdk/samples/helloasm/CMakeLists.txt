# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The assembly sample, HELLOASM.EXE: NASM's object, linked with the SDK's clang without the C library (D265). The
# toolchain file finds the SDK's NASM and gives it the sysroot's include directory, where dos64/dos64.inc is.

cmake_minimum_required(VERSION 3.25)
project(helloasm LANGUAGES C ASM_NASM)

add_executable(helloasm helloasm.asm)
set_target_properties(helloasm PROPERTIES OUTPUT_NAME HELLOASM SUFFIX ".EXE" LINKER_LANGUAGE C)
target_link_options(helloasm PRIVATE -nostdlib)