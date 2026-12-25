# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds NETUSE.EXE, which maps a server's share to a drive letter, uses it and drops it, with the DOS64 SDK:
# configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(netuse LANGUAGES C)

add_executable(netuse netuse.c)
target_compile_options(netuse PRIVATE -Wall -Wextra)
set_target_properties(netuse PROPERTIES OUTPUT_NAME NETUSE SUFFIX ".EXE")