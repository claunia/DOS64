# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds CTRLC.EXE, Ctrl+C, Ctrl+Break and critical errors handled by a program, with the DOS64 SDK: configure with
# the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(ctrlc LANGUAGES C)

add_executable(ctrlc ctrlc.c)
target_compile_options(ctrlc PRIVATE -Wall -Wextra)
set_target_properties(ctrlc PROPERTIES OUTPUT_NAME CTRLC SUFFIX ".EXE")