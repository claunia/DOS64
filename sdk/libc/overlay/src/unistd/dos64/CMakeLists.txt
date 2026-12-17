# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The unistd functions of DOS64.

foreach(function read write close lseek dup dup2 isatty access chdir getcwd rmdir unlink getpid getppid ftruncate fsync
                 link readlink symlink pathconf)
  add_entrypoint_object(
    ${function}
    SRCS
      ${function}.cpp
    HDRS
      ../${function}.h
    DEPENDS
      libc.hdr.stdio_macros
      libc.hdr.unistd_macros
      libc.hdr.types.off_t
      libc.hdr.types.pid_t
      libc.hdr.types.ssize_t
      libc.include.unistd
      libc.src.__support.common
      libc.src.__support.OSUtil.osutil
      libc.src.errno.errno
  )
endforeach()

add_entrypoint_object(
  truncate
  SRCS
    truncate.cpp
  HDRS
    ../truncate.h
  DEPENDS
    .ftruncate
    libc.hdr.types.off_t
    libc.include.unistd
    libc.src.__support.OSUtil.osutil
    libc.src.errno.errno
)