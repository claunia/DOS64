# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SORTDEMO.EXE, which shows six sorting algorithms as bars that move, with the DOS64 SDK: configure with the
# SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(sortdemo LANGUAGES C)

add_executable(sortdemo sortdemo.c)
target_compile_options(sortdemo PRIVATE -Wall -Wextra)
set_target_properties(sortdemo PROPERTIES OUTPUT_NAME SORTDEMO SUFFIX ".EXE")