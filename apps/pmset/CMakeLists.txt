# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# Builds PMSET.EXE with the DOS64 SDK.

cmake_minimum_required(VERSION 3.25)
project(pmset LANGUAGES C)

add_executable(pmset pmset.c settings.c)
target_compile_options(pmset PRIVATE -Wall -Wextra)
set_target_properties(pmset PROPERTIES OUTPUT_NAME PMSET SUFFIX ".EXE" C_STANDARD 17)