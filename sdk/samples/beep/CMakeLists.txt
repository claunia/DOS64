# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds BEEP.EXE, which plays tones and a tune, with the DOS64 SDK: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(beep LANGUAGES C)

add_executable(beep beep.c)
target_compile_options(beep PRIVATE -Wall -Wextra)
set_target_properties(beep PROPERTIES OUTPUT_NAME BEEP SUFFIX ".EXE")