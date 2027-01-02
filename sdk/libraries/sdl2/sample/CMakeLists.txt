# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SDL2DEMO.EXE, SDL 2's sample, with the DOS64 SDK and the SDL2 package: configure with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(sdl2demo LANGUAGES C)

find_package(SDL2 CONFIG REQUIRED)

add_executable(sdl2demo sdl2demo.c)
target_compile_options(sdl2demo PRIVATE -Wall -Wextra)
target_link_libraries(sdl2demo PRIVATE SDL2::SDL2)
set_target_properties(sdl2demo PROPERTIES OUTPUT_NAME SDL2DEMO SUFFIX ".EXE")