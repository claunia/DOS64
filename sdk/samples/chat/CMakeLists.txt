# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds CHAT.EXE, a chat between computers on a network that find each other by UDP broadcasts, with the DOS64
# SDK: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(chat LANGUAGES C)

add_executable(chat chat.c)
target_compile_options(chat PRIVATE -Wall -Wextra)
set_target_properties(chat PROPERTIES OUTPUT_NAME CHAT SUFFIX ".EXE")