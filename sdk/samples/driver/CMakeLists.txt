# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SAMPLE.SYS, a sample DOS64 driver, with the DOS64 SDK.
#
# A MODULE library is a driver. Drivers run in the kernel, which leaves the vector registers to programs, so they are
# compiled without them.

cmake_minimum_required(VERSION 3.25)
project(sample_driver LANGUAGES C)

add_library(sample MODULE sample.c)
set_target_properties(sample PROPERTIES OUTPUT_NAME SAMPLE SUFFIX ".SYS")
target_compile_options(sample PRIVATE -mgeneral-regs-only)