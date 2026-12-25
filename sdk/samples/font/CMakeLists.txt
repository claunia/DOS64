# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds FONT.EXE, which loads a text mode font of its own, redraws characters and puts the original back, with the
# DOS64 SDK: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(font LANGUAGES C)

add_executable(font font.c)
target_compile_options(font PRIVATE -Wall -Wextra)
set_target_properties(font PROPERTIES OUTPUT_NAME FONT SUFFIX ".EXE")