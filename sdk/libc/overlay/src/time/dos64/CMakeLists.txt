# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The time functions of DOS64: the clocks through the internal clock_gettime, and nanosleep, which lets the program's
# other threads run (D084).
#
# clock, clock_gettime, gettimeofday and timespec_get are LLVM's Linux ones, which only use the internal clock_gettime.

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

add_entrypoint_object(
  clock_gettime
  SRCS
    clock_gettime.cpp
  HDRS
    ../clock_gettime.h
  DEPENDS
    libc.hdr.types.clockid_t
    libc.hdr.types.struct_timespec
    libc.src.__support.time.clock_gettime
    libc.src.errno.errno
)

add_entrypoint_object(
  gettimeofday
  SRCS
    gettimeofday.cpp
  HDRS
    ../gettimeofday.h
  DEPENDS
    libc.hdr.time_macros
    libc.hdr.types.suseconds_t
    libc.src.__support.time.clock_gettime
    libc.src.__support.time.units
    libc.src.errno.errno
)

add_entrypoint_object(
  nanosleep
  SRCS
    nanosleep.cpp
  HDRS
    ../nanosleep.h
  DEPENDS
    libc.hdr.types.struct_timespec
    libc.src.errno.errno
    libc.src.pthread.dos64.fiber
)