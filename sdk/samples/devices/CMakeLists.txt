# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds DEVICES.EXE, which lists the audio devices and sets their defaults and volumes, with the DOS64 SDK: configure
# with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(devices LANGUAGES C)

add_executable(devices devices.c)
target_compile_options(devices PRIVATE -Wall -Wextra)
set_target_properties(devices PROPERTIES OUTPUT_NAME DEVICES SUFFIX ".EXE")