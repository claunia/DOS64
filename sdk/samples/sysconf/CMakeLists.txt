# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SYSCONF.EXE, DOS64's version, the processor, memory, modules and CONFIG.SYS, with the DOS64 SDK: configure with
# the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(sysconf LANGUAGES C)

add_executable(sysconf sysconf.c)
target_compile_options(sysconf PRIVATE -Wall -Wextra)
set_target_properties(sysconf PROPERTIES OUTPUT_NAME SYSCONF SUFFIX ".EXE")