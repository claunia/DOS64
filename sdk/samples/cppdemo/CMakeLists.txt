# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds CPPDEMO.EXE, C++'s classes, templates, containers, strings, streams, exceptions and RTTI, with the DOS64
# SDK: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(cppdemo LANGUAGES CXX)

add_executable(cppdemo cppdemo.cpp)
target_compile_options(cppdemo PRIVATE -Wall -Wextra)
set_target_properties(cppdemo PROPERTIES OUTPUT_NAME CPPDEMO SUFFIX ".EXE" CXX_STANDARD 20)