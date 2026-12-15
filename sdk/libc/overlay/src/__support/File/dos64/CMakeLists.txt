# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# FILE streams on DOS64 handles.

add_object_library(
  file
  SRCS
    file.cpp
  HDRS
    file.h
  DEPENDS
    libc.hdr.stdio_macros
    libc.hdr.types.FILE
    libc.hdr.types.off_t
    libc.src.__support.CPP.new
    libc.src.__support.OSUtil.osutil
    libc.src.__support.alloc_checker
    libc.src.__support.error_or
    libc.src.__support.File.file
    libc.src.errno.errno
)

add_object_library(
  dos64_dir
  SRCS
    dir.cpp
  DEPENDS
    libc.hdr.types.struct_dirent
    libc.src.__support.CPP.span
    libc.src.__support.OSUtil.osutil
    libc.src.__support.error_or
    libc.src.__support.macros.config
    libc.src.__support.File.dir
    libc.src.string.memory_utils.inline_memcpy
)