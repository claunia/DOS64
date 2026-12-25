# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds PING.EXE, which sends ICMP echo requests to a host and times the replies, with the DOS64 SDK: configure
# with the SDK's toolchain file.

cmake_minimum_required(VERSION 3.25)
project(ping LANGUAGES C)

add_executable(ping ping.c)
target_compile_options(ping PRIVATE -Wall -Wextra)
set_target_properties(ping PROPERTIES OUTPUT_NAME PING SUFFIX ".EXE")