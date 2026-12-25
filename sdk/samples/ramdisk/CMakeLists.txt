# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds RAMDISK.SYS, a driver of a block device, a disk in memory of the size its command line gives, with the DOS64
# SDK.
#
# A MODULE library is a driver. Drivers run in the kernel, which leaves the vector registers to programs, so they are
# compiled without them.

cmake_minimum_required(VERSION 3.25)
project(ramdisk LANGUAGES C)

add_library(ramdisk MODULE ramdisk.c)
set_target_properties(ramdisk PROPERTIES OUTPUT_NAME RAMDISK SUFFIX ".SYS")
target_compile_options(ramdisk PRIVATE -mgeneral-regs-only)