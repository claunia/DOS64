# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds WORDFREQ.EXE, which counts the words of files, in C++, with the DOS64 SDK: configure with the SDK's toolchain
# file.

cmake_minimum_required(VERSION 3.25)
project(wordfreq LANGUAGES CXX)

add_executable(wordfreq wordfreq.cpp)
target_compile_options(wordfreq PRIVATE -Wall -Wextra)
set_target_properties(wordfreq PROPERTIES OUTPUT_NAME WORDFREQ SUFFIX ".EXE" CXX_STANDARD 20)