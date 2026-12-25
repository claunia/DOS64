# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds DLL.EXE and its DLL, DLLDEMO.DLL, with the DOS64 SDK: configure with the SDK's toolchain file. The DLL's
# exports are those of dlldemo.def, given to the linker; linking DLL.EXE with the DLL's target links it with the
# import library the linker made from them.

cmake_minimum_required(VERSION 3.25)
project(dll LANGUAGES C)

add_library(dlldemo SHARED dlldemo.c)
target_compile_options(dlldemo PRIVATE -Wall -Wextra)
target_link_options(dlldemo PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/dlldemo.def")
set_target_properties(dlldemo PROPERTIES OUTPUT_NAME DLLDEMO SUFFIX ".DLL" LINK_DEPENDS
                                         "${CMAKE_CURRENT_SOURCE_DIR}/dlldemo.def")

add_executable(dll dll.c)
target_compile_options(dll PRIVATE -Wall -Wextra)
target_link_libraries(dll PRIVATE dlldemo)
set_target_properties(dll PROPERTIES OUTPUT_NAME DLL SUFFIX ".EXE")