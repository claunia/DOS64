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
# Unit tests for the network's protocols (net/core), built for the host.

set(net "${PROJECT_SOURCE_DIR}/net")

dos64_add_unit_test(net_tests
    SOURCES addr_tests.cpp dhcp_tests.cpp dns_tests.cpp loopback_tests.cpp multicast_tests.cpp netcfg_tests.cpp printers_tests.cpp
            stack_tests.cpp tcp_sack_tests.cpp tcp_tests.cpp "${net}/core/addr.c" "${net}/core/checksum.c" "${net}/core/dhcp.c"
            "${net}/core/dns.c" "${net}/core/icmp.c" "${net}/core/igmp.c" "${net}/core/netcfg.c" "${net}/core/printers.c"
            "${net}/core/stack.c" "${net}/core/tcp.c" "${net}/core/tcp_sack.c" "${net}/core/udp.c"
    LIBRARIES dos64_base dos64_wificfg)
target_include_directories(net_tests PRIVATE "${net}/include" "${net}"
                                             "${PROJECT_SOURCE_DIR}/kernel/include")