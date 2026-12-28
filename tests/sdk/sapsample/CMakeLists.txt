# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds SAPSAMPL.APP, the sample program of the Sapphire Developer's Guide and Reference.

# tag::build[]
cmake_minimum_required(VERSION 3.25)
project(sapsample LANGUAGES C)

add_executable(sapsample sapsample.c)
dos64_sapphire_app(sapsample)
sapphire_add_resources(sapsample
                       "${CMAKE_CURRENT_SOURCE_DIR}/sapsample.srs")
target_compile_options(sapsample PRIVATE -Wall -Wextra)
set_target_properties(sapsample PROPERTIES OUTPUT_NAME SAPSAMPL C_STANDARD 17)
# end::build[]