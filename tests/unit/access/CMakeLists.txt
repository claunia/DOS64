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
# Unit tests for the kernel's keyboard access aids (kernel/src/console/access.c) and SerialKeys
# (kernel/src/console/serialkeys.c), and for the ACCESS program's settings (apps/access/settings.c), built for the host.

set(kernel "${PROJECT_SOURCE_DIR}/kernel/src")

dos64_add_unit_test(access_tests SOURCES access_tests.cpp serialkeys_tests.cpp "${kernel}/console/access.c"
                    "${kernel}/console/serialkeys.c" LIBRARIES dos64_kbd)
target_include_directories(access_tests PRIVATE "${kernel}")

# Tests of the ACCESS program's settings file, built from its own sources.
set(access "${PROJECT_SOURCE_DIR}/apps/access")

dos64_add_unit_test(access_ini_tests SOURCES access_ini_tests.cpp "${access}/settings.c" LIBRARIES dos64_shell)
target_include_directories(access_ini_tests PRIVATE "${access}" "${PROJECT_SOURCE_DIR}/kernel/include")