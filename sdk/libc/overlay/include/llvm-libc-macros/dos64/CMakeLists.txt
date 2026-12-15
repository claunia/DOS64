# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The macro headers of DOS64: errno values, signals and clocks.

add_header(
  error_number_macros
  HDR
    error-number-macros.h
)

add_header(
  signal_macros
  HDR
    signal-macros.h
)

add_header(
  time_macros
  HDR
    time-macros.h
)