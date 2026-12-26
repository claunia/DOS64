# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds HELLO.APP, a minimal Sapphire program (D343, D344), with the DOS64 SDK: configure with the SDK's
# toolchain file. Resources come from hello.srs, compiled by SRSC and embedded in the .rsrc and .icon sections.

cmake_minimum_required(VERSION 3.25)
project(saphello LANGUAGES C CXX)

add_executable(saphello saphello.c)
dos64_sapphire_app(saphello)
sapphire_add_resources(saphello "${CMAKE_CURRENT_SOURCE_DIR}/hello.srs")
set_target_properties(saphello PROPERTIES OUTPUT_NAME HELLO C_STANDARD 17 CXX_STANDARD 17)
