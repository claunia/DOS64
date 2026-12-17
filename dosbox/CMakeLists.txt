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
# DOSBox Staging integration (VDM).

# The VDM, built with the SDK as its users build programs (D003, D085, D087): DOSBox Staging's core, from the
# submodule with DOS64's patches, and DOS64's frontend.
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(vdm "${CMAKE_CURRENT_SOURCE_DIR}/vdm" VDM.EXE)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/vdm/VDM.EXE" DESTINATION DOS64/VDM.EXE DEPENDS sdk-program-vdm)
endif()