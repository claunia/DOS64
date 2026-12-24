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
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Unit tests of the IFS manager (D392): the kernel's router (kernel/src/fs/ifs.c) with a fake file system driver.

set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(ifs_router_tests SOURCES router_tests.cpp "${kernel}/src/fs/ifs.c" LIBRARIES dos64_base dos64_fs)
target_include_directories(ifs_router_tests PRIVATE "${kernel}/src" "${kernel}/include")

# <dos64/ifs.h> and <dos64/driver.h> declare the kernel's exports, whose __declspec the host has no use for; the tests
# define the FSH_* helpers as the kernel does.
foreach(test ifs_router_tests)
    target_compile_definitions(${test} PRIVATE DOS64_KERNEL_BUILD=1)
    target_compile_options(${test} PRIVATE -fdeclspec -Wno-ignored-attributes)
endforeach()