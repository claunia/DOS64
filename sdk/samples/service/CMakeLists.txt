# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SERVICE.EXE, a TSR that offers the NOTES multiplex service, and CALLER.EXE, which calls it, with the DOS64
# SDK: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(service LANGUAGES C)

add_executable(service service.c notes.h)
target_compile_options(service PRIVATE -Wall -Wextra)
set_target_properties(service PROPERTIES OUTPUT_NAME SERVICE SUFFIX ".EXE")

add_executable(caller caller.c notes.h)
target_compile_options(caller PRIVATE -Wall -Wextra)
set_target_properties(caller PROPERTIES OUTPUT_NAME CALLER SUFFIX ".EXE")