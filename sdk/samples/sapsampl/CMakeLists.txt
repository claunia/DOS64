# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SAPSAMPL.APP, the Sapphire sample with a window, a menu bar and a dialog from its resources, which the
# Sapphire Developer's Guide and Reference builds step by step.

# tag::build[]
cmake_minimum_required(VERSION 3.25)
project(sapsampl LANGUAGES C)

add_executable(sapsampl sapsampl.c)
dos64_sapphire_app(sapsampl)
sapphire_add_resources(sapsampl
                       "${CMAKE_CURRENT_SOURCE_DIR}/sapsampl.srs")
target_compile_options(sapsampl PRIVATE -Wall -Wextra)
set_target_properties(sapsampl PROPERTIES OUTPUT_NAME SAPSAMPL C_STANDARD 17)
# end::build[]