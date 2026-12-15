# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The fcntl functions of DOS64.

foreach(function open creat fcntl)
  add_entrypoint_object(
    ${function}
    SRCS
      ${function}.cpp
    HDRS
      ../${function}.h
    DEPENDS
      libc.hdr.fcntl_macros
      libc.hdr.sys_stat_macros
      libc.hdr.types.mode_t
      libc.include.fcntl
      libc.src.__support.common
      libc.src.__support.OSUtil.osutil
      libc.src.errno.errno
  )
endforeach()