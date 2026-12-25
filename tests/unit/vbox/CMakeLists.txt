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
# Unit tests for VBOXSF.IFS (drivers/vbox): the VMM device's requests, HGCM's calls and the shared folders service's,
# against a fake VMM device, built for the host.

set(vbox "${PROJECT_SOURCE_DIR}/drivers/vbox")

dos64_add_unit_test(vbox_tests
    SOURCES hgcm_tests.cpp "${vbox}/hgcm.c" "${vbox}/shflcall.c"
    LIBRARIES dos64_base)
target_include_directories(vbox_tests PRIVATE "${vbox}")

# VBOXSF.IFS through the kernel's router, made from its exports as the kernel makes a loaded FSD, with drivers/fs's
# adapter; the test gives the FSH_* helpers and dos64k_* functions the driver and the router call, the PCI bus with
# the VMM device, and the request port the fake's in vmmport.c's place.
set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(vboxsfifs_tests
    SOURCES vboxsfifs_tests.cpp "${vbox}/vboxsf.c" "${vbox}/hgcm.c" "${vbox}/shflcall.c" "${vbox}/vboxsffs.c"
            "${kernel}/src/fs/ifs.c" "${PROJECT_SOURCE_DIR}/drivers/fs/fsd.c"
    LIBRARIES dos64_base dos64_fs dos64_nls)
target_include_directories(vboxsfifs_tests PRIVATE "${vbox}" "${kernel}/src" "${kernel}/include"
                                                   "${PROJECT_SOURCE_DIR}/drivers/fs")
target_compile_definitions(vboxsfifs_tests PRIVATE DOS64_KERNEL_BUILD=1)
target_compile_options(vboxsfifs_tests PRIVATE -fdeclspec -Wno-ignored-attributes)