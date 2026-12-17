# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The sys/statvfs functions of DOS64: a drive's size and free space.

add_header_library(
  statvfs_utils
  HDRS
    statvfs_utils.h
  DEPENDS
    libc.hdr.limits_macros
    libc.include.sys_statvfs
    libc.src.__support.common
    libc.src.__support.OSUtil.osutil
    libc.src.errno.errno
)

foreach(function statvfs fstatvfs)
  add_entrypoint_object(
    ${function}
    SRCS
      ${function}.cpp
    HDRS
      ../${function}.h
    DEPENDS
      .statvfs_utils
      libc.hdr.limits_macros
      libc.include.sys_statvfs
      libc.src.__support.OSUtil.osutil
      libc.src.errno.errno
  )
endforeach()