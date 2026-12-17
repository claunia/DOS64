# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The sys/time functions of DOS64.

add_entrypoint_object(
  utimes
  SRCS
    utimes.cpp
  HDRS
    ../utimes.h
  DEPENDS
    libc.hdr.types.struct_timeval
    libc.include.sys_time
    libc.src.__support.common
    libc.src.__support.OSUtil.osutil
    libc.src.errno.errno
)