# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds MANDEL.EXE, which draws the Mandelbrot set and zooms in on it with the mouse, with the DOS64 SDK: configure
# with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(mandel LANGUAGES C)

add_executable(mandel mandel.c)
target_compile_options(mandel PRIVATE -Wall -Wextra)
set_target_properties(mandel PROPERTIES OUTPUT_NAME MANDEL SUFFIX ".EXE")