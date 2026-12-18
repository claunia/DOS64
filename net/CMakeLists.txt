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
# The network: the kernel's interfaces, which loadable NIC drivers add, and its stack (D128).

target_include_directories(kernel PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_sources(kernel PRIVATE core/ipstack.c core/netif.c)
target_link_libraries(kernel PRIVATE dos64_net)

# The NIC drivers: loadable .SYS files built with the SDK, in \DOS64 for DEVICE= or DEVLOAD.
if(DOS64_BUILD_SDK)
    foreach(driver virtio)
        string(TOUPPER ${driver} name)
        dos64_add_sdk_program(net-${driver} "${PROJECT_SOURCE_DIR}/drivers/net/${driver}" ${name}.SYS)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/net-${driver}/${name}.SYS" DESTINATION DOS64/${name}.SYS
                         DEPENDS sdk-program-net-${driver})
    endforeach()
endif()