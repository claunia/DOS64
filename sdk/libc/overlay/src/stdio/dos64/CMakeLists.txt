# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The stdio functions that depend on DOS64: the standard streams, remove and rename.

add_entrypoint_object(
  remove
  SRCS
    remove.cpp
  HDRS
    ../remove.h
  DEPENDS
    libc.src.__support.OSUtil.osutil
    libc.src.errno.errno
)

add_entrypoint_object(
  rename
  SRCS
    rename.cpp
  HDRS
    ../rename.h
  DEPENDS
    libc.src.__support.OSUtil.osutil
    libc.src.errno.errno
)

foreach(stream stdin stdout stderr)
  add_entrypoint_object(
    ${stream}
    SRCS
      ${stream}.cpp
    HDRS
      ../${stream}.h
    DEPENDS
      libc.hdr.types.FILE
      libc.src.__support.File.platform_file
  )
endforeach()

add_entrypoint_object(
  fdopen
  SRCS
    fdopen.cpp
  HDRS
    ../fdopen.h
  DEPENDS
    libc.src.__support.File.file
    libc.src.__support.File.platform_file
    libc.src.__support.OSUtil.osutil
    libc.src.errno.errno
)