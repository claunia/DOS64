# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The time functions of DOS64: ISO C's clocks, through the internal clock_gettime (D111).
#
# clock and timespec_get are LLVM's Linux ones, which only use the internal clock_gettime.

add_entrypoint_object(
  timespec_get
  SRCS
    timespec_get.cpp
  HDRS
    ../timespec_get.h
  DEPENDS
    libc.hdr.time_macros
    libc.hdr.types.struct_timespec
    libc.src.__support.time.clock_gettime
    libc.src.errno.errno
)

add_entrypoint_object(
  clock
  SRCS
    clock.cpp
  HDRS
    ../clock.h
  DEPENDS
    libc.hdr.time_macros
    libc.hdr.types.clock_t
    libc.src.__support.time.units
    libc.src.__support.time.clock_gettime
    libc.src.__support.CPP.limits
    libc.src.errno.errno
)