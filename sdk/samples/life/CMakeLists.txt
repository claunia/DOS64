# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds LIFE.EXE, which Conway's game of life with the mouse, with the DOS64 SDK: configure with the SDK's toolchain
# file.

cmake_minimum_required(VERSION 3.25)
project(life LANGUAGES C)

add_executable(life life.c)
target_compile_options(life PRIVATE -Wall -Wextra)
set_target_properties(life PROPERTIES OUTPUT_NAME LIFE SUFFIX ".EXE")