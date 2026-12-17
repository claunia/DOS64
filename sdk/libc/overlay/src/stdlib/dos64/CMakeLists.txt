# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The stdlib functions that depend on DOS64: the heap and abort.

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
      libc.src.__support.OSUtil.osutil
      libc.src.string.memory_utils.inline_memcpy
  )
endforeach()

add_entrypoint_object(
  realpath
  SRCS
    realpath.cpp
  HDRS
    ../realpath.h
  DEPENDS
    libc.hdr.limits_macros
    libc.src.__support.OSUtil.osutil
    libc.src.errno.errno
    libc.src.stdlib.malloc
    libc.src.string.memcpy
    libc.src.string.strlen
)