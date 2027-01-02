# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SDL3DEMO.EXE, SDL 3's sample, with the DOS64 SDK and the SDL3 package: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(sdl3demo LANGUAGES C)

find_package(SDL3 CONFIG REQUIRED)

add_executable(sdl3demo sdl3demo.c)
target_compile_options(sdl3demo PRIVATE -Wall -Wextra)
target_link_libraries(sdl3demo PRIVATE SDL3::SDL3)
set_target_properties(sdl3demo PROPERTIES OUTPUT_NAME SDL3DEMO SUFFIX ".EXE")