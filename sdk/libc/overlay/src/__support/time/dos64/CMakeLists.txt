# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The internal clock of the C library on DOS64.

add_object_library(
  clock_gettime
  HDRS
    ../clock_gettime.h
  SRCS
    clock_gettime.cpp
  DEPENDS
    libc.config.app_h
    libc.hdr.errno_macros
    libc.hdr.time_macros
    libc.hdr.types.struct_timespec
    libc.hdr.types.clockid_t
    libc.src.__support.common
    libc.src.__support.error_or
    libc.src.__support.OSUtil.osutil
)