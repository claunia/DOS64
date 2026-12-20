# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds libdos64, the typed syscall wrappers, names and paths, and the stack probe, into the DOS64 sysroot.
#
# A project of its own, configured with the SDK's toolchain file after the C library is in the sysroot. The license of
# what it builds is Apache-2.0 WITH LLVM-exception, as for the rest of the SDK's runtime (decision D027).

cmake_minimum_required(VERSION 3.25)
project(libdos64 LANGUAGES C ASM)

add_library(dos64 STATIC arguments.c dos.c dos64.c entropy.c errors.c names.c pipe.c chkstk.S)
target_include_directories(dos64 PRIVATE include)
target_compile_options(dos64 PRIVATE -Wall -Wextra)

install(TARGETS dos64 ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)