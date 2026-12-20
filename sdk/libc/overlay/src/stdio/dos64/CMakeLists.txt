# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The stdio functions that depend on DOS64: the standard streams, remove and rename, and DOS64's own extensions:
# a stream's handle, its binary or text mode and 64-bit seeking (D111, D114, D256).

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
  dos64_fileno
  SRCS
    dos64_fileno.cpp
  HDRS
    ../dos64_fileno.h
  DEPENDS
    libc.hdr.types.FILE
    libc.src.__support.File.file
    libc.src.__support.File.platform_file
)

add_entrypoint_object(
  dos64_set_binary
  SRCS
    dos64_set_binary.cpp
  HDRS
    ../dos64_set_binary.h
  DEPENDS
    libc.hdr.types.FILE
    libc.src.__support.File.file
    libc.src.__support.File.platform_file
)

add_entrypoint_object(
  dos64_fseek64
  SRCS
    dos64_fseek64.cpp
  HDRS
    ../dos64_fseek64.h
  DEPENDS
    libc.hdr.types.FILE
    libc.src.__support.File.file
    libc.src.__support.File.platform_file
    libc.src.errno.errno
)

add_entrypoint_object(
  dos64_ftell64
  SRCS
    dos64_ftell64.cpp
  HDRS
    ../dos64_ftell64.h
  DEPENDS
    libc.hdr.types.FILE
    libc.src.__support.File.file
    libc.src.__support.File.platform_file
    libc.src.errno.errno
)

add_entrypoint_object(
  dos64_fdopen
  SRCS
    dos64_fdopen.cpp
  HDRS
    ../dos64_fdopen.h
  DEPENDS
    libc.hdr.types.FILE
    libc.src.__support.File.file
    libc.src.__support.File.platform_file
    libc.src.errno.errno
)