# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SNAP.EXE, a TSR that saves the screen to a file at a hot key, with the DOS64 SDK: configure with the
# SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(snap LANGUAGES C)

add_executable(snap snap.c)
target_compile_options(snap PRIVATE -Wall -Wextra)
set_target_properties(snap PROPERTIES OUTPUT_NAME SNAP SUFFIX ".EXE")