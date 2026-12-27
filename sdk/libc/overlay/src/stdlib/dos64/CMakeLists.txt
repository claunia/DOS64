# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The stdlib functions that depend on DOS64: the heap, abort, and what the
# start-up code tells the library about the program.

add_entrypoint_object(
  dos64_app_init
  SRCS
    app_init.cpp
  HDRS
    ../dos64_app_init.h
  DEPENDS
    libc.config.app_h
    libc.src.__support.OSUtil.osutil
    libc.src.stdlib.malloc
)

add_header_library(
  abort_utils
  HDRS
    abort_utils.h
  DEPENDS
    libc.src.__support.OSUtil.osutil
)

foreach(function malloc free realloc calloc aligned_alloc)
  add_entrypoint_object(
    ${function}
    SRCS
      ${function}.cpp
    HDRS
      ../${function}.h
      heap.h
    DEPENDS
      libc.src.__support.block
      libc.src.__support.CPP.new
      libc.src.__support.CPP.span
      libc.src.__support.freelist_heap
      libc.src.__support.libc_errno
      libc.src.__support.OSUtil.osutil
      libc.src.string.memory_utils.inline_memcpy
      libc.hdr.errno_macros
  )
endforeach()

add_entrypoint_object(
  dos64_setenv
  SRCS
    dos64_setenv.cpp
  HDRS
    ../dos64_setenv.h
  DEPENDS
    libc.config.app_h
    libc.src.__support.CPP.string_view
    libc.src.__support.common
    libc.src.__support.libc_errno
    libc.src.stdlib.environ_internal
    libc.src.stdlib.free
    libc.src.stdlib.malloc
)