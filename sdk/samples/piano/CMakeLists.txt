# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds PIANO.EXE, which plays the keyboard as a piano, with the DOS64 SDK: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(piano LANGUAGES C)

add_executable(piano piano.c)
target_compile_options(piano PRIVATE -Wall -Wextra)
set_target_properties(piano PROPERTIES OUTPUT_NAME PIANO SUFFIX ".EXE")