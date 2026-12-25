# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds FIRE.EXE, which the fire demo effect in mode 13h, with the DOS64 SDK: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(fire LANGUAGES C)

add_executable(fire fire.c)
target_compile_options(fire PRIVATE -Wall -Wextra)
set_target_properties(fire PROPERTIES OUTPUT_NAME FIRE SUFFIX ".EXE")