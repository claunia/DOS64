# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# lib/tui: the text-mode user interface DOS64's programs share, under the SDK runtime's licence so that any program may
# use it (D278). Programs built with the SDK compile its sources, backend/dos64.c and lib/nls's; the host builds it for
# the tests.

add_library(dos64_tui STATIC src/dialog.c src/menu.c src/screen.c src/views.c)
target_include_directories(dos64_tui PUBLIC include)