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
# Host tools a target build needs, such as mkimage, mkpkg and cpi2c. They are built from this same source tree as a
# separate host-mode project in <build>/host-tools, with the host compiler. Depend on the dos64_host_tools target before
# running one.

include_guard(GLOBAL)

include(ExternalProject)

set(DOS64_HOST_TOOLS_DIR "${CMAKE_BINARY_DIR}/host-tools")
set(DOS64_MKIMAGE "${DOS64_HOST_TOOLS_DIR}/tools/mkimage/mkimage")
set(DOS64_CPI2C "${DOS64_HOST_TOOLS_DIR}/tools/cpi2c/cpi2c")
set(DOS64_MKPKG "${DOS64_HOST_TOOLS_DIR}/tools/mkpkg/mkpkg")
set(DOS64_ZIC "${DOS64_HOST_TOOLS_DIR}/tools/zic/zic")
set(DOS64_GEMFONTS "${DOS64_HOST_TOOLS_DIR}/tools/gemfonts/gemfonts")
set(DOS64_SRSC "${DOS64_HOST_TOOLS_DIR}/tools/srsc/srsc")

ExternalProject_Add(dos64_host_tools
    SOURCE_DIR "${PROJECT_SOURCE_DIR}"
    BINARY_DIR "${DOS64_HOST_TOOLS_DIR}"
    CMAKE_ARGS -G Ninja -DDOS64_HOST=ON -DDOS64_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release
    BUILD_COMMAND "${CMAKE_COMMAND}" --build "${DOS64_HOST_TOOLS_DIR}" --target mkimage cpi2c mkpkg zic gemfonts srsc
    INSTALL_COMMAND ""
    BUILD_ALWAYS ON
    BUILD_BYPRODUCTS "${DOS64_MKIMAGE}" "${DOS64_CPI2C}" "${DOS64_MKPKG}" "${DOS64_ZIC}" "${DOS64_GEMFONTS}" "${DOS64_SRSC}")