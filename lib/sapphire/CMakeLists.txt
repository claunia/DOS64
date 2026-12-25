# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# lib/sapphire: Sapphire, DOS64's library for graphical programs, under the SDK runtime's licence so that any program
# may use it (D251, D269, D402). The components (drawing, windows and events, controls and resources) live here and
# are linked into SAPPHIRE.EXE, the host that runs Sapphire's programs; programs built with the SDK carry only the
# bindings in sdk/sapphire, never the components. The host builds this library for the unit tests.
# The headers are private to the components (src/sap_*.h), not installed; programs use the bindings' headers.

add_library(dos64_sapphire STATIC src/draw.c src/window.c src/control.c src/resource.c src/font.c src/ttf_check.c src/gpos.c src/bitmap_font.c)
target_include_directories(dos64_sapphire PUBLIC src)
target_include_directories(dos64_sapphire PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/stb")
# The text encodings convert through DOS64's code pages (D269), under the same licence.
target_link_libraries(dos64_sapphire PUBLIC dos64_nls)
