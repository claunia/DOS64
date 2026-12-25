# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds PLASMA.EXE, which the plasma demo effect in mode 13h, with the DOS64 SDK: configure with the SDK's toolchain
# file.

cmake_minimum_required(VERSION 3.25)
project(plasma LANGUAGES C)

add_executable(plasma plasma.c)
target_compile_options(plasma PRIVATE -Wall -Wextra)
set_target_properties(plasma PROPERTIES OUTPUT_NAME PLASMA SUFFIX ".EXE")