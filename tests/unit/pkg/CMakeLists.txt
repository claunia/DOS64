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
# Unit tests for lib/pkg, and for PKG's reading of FreeDOS's FDNPKG.CFG, its lines in AUTOEXEC.BAT and its rewriting
# of the lines of drivers an upgrade renamed.

dos64_add_unit_test(pkg_tests SOURCES zip_tests.cpp manifest_tests.cpp resolve_tests.cpp index_tests.cpp
                            install_tests.cpp groups_tests.cpp
                    LIBRARIES dos64_pkg)

dos64_add_unit_test(pkg_app_tests SOURCES fdnpkg_tests.cpp "${PROJECT_SOURCE_DIR}/apps/pkg/fdnpkg.c"
                                        autoexec_tests.cpp "${PROJECT_SOURCE_DIR}/apps/pkg/autoexec.c"
                                        config_tests.cpp "${PROJECT_SOURCE_DIR}/apps/pkg/config.c"
                    LIBRARIES dos64_pkg dos64_names)
target_include_directories(pkg_app_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/pkg")