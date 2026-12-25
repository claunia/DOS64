# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds TIMER.SYS, a driver of a character device of a high-resolution timer, and TIMER.EXE, which reads and sets it,
# with the DOS64 SDK.
#
# A MODULE library is a driver. Drivers run in the kernel, which leaves the vector registers to programs, so they are
# compiled without them.

cmake_minimum_required(VERSION 3.25)
project(chardev LANGUAGES C)

add_library(timerdrv MODULE timerdrv.c)
set_target_properties(timerdrv PROPERTIES OUTPUT_NAME TIMER SUFFIX ".SYS")
target_compile_options(timerdrv PRIVATE -mgeneral-regs-only)

add_executable(timer timer.c)
target_compile_options(timer PRIVATE -Wall -Wextra)
set_target_properties(timer PROPERTIES OUTPUT_NAME TIMER SUFFIX ".EXE")