# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The sys/stat functions of DOS64.

foreach(function stat lstat fstat mkdir chmod fchmod)
  add_entrypoint_object(
    ${function}
    SRCS
      ${function}.cpp
    HDRS
      ../${function}.h
    DEPENDS
      libc.hdr.sys_stat_macros
      libc.hdr.types.struct_stat
      libc.hdr.types.mode_t
      libc.include.sys_stat
      libc.src.__support.common
      libc.src.__support.OSUtil.osutil
      libc.src.errno.errno
  )
endforeach()

add_entrypoint_object(
  futimens
  SRCS
    futimens.cpp
  HDRS
    ../futimens.h
  DEPENDS
    libc.hdr.types.struct_timespec
    libc.include.sys_stat
    libc.src.__support.common
    libc.src.__support.OSUtil.osutil
    libc.src.errno.errno
)