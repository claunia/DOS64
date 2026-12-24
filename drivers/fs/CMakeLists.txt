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
# The installable file systems' drivers, built with the SDK as the other loadable drivers are (D163): UDF.IFS in
# \DOS64, for IFS= or DEVLOAD; and ext4's reader over lwext4 as a library, built freestanding as its driver will build
# it.

if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(fs-ext4 "${CMAKE_CURRENT_SOURCE_DIR}/ext4" libext4read.a NO_DEBUG)

    dos64_add_sdk_program(fs-udf "${CMAKE_CURRENT_SOURCE_DIR}/udf" UDF.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/fs-udf/UDF.IFS" DESTINATION DOS64/UDF.IFS
                     DEPENDS sdk-program-fs-udf)
endif()