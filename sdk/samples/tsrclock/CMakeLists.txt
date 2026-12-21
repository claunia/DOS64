# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds TSRCLOCK.EXE, a resident clock in a corner of the screen, with the DOS64 SDK: configure with the SDK's
# toolchain file.

cmake_minimum_required(VERSION 3.25)
project(tsrclock LANGUAGES C)

add_executable(tsrclock tsrclock.c)
target_compile_options(tsrclock PRIVATE -Wall -Wextra)
set_target_properties(tsrclock PROPERTIES OUTPUT_NAME TSRCLOCK SUFFIX ".EXE")