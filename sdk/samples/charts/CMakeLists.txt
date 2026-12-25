# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds CHARTS.EXE, which draws a year's sales as a bar, a line and a pie chart, with the DOS64 SDK: configure with the
# SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(charts LANGUAGES C)

add_executable(charts charts.c)
target_compile_options(charts PRIVATE -Wall -Wextra)
set_target_properties(charts PROPERTIES OUTPUT_NAME CHARTS SUFFIX ".EXE")