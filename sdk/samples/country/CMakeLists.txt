# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds COUNTRY.EXE, the country's formats, tables, code pages and keyboard layout, with the DOS64 SDK: configure with
# the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(country LANGUAGES C)

add_executable(country country.c)
target_compile_options(country PRIVATE -Wall -Wextra)
set_target_properties(country PROPERTIES OUTPUT_NAME COUNTRY SUFFIX ".EXE")