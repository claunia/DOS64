# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The operating system utilities of the C library on DOS64.

add_object_library(
  dos64_util
  SRCS
    exit.cpp
  HDRS
    io.h
    syscall.h
  DEPENDS
    libc.hdr.errno_macros
    libc.src.__support.common
    libc.src.__support.CPP.string_view
)