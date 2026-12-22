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
# Unit tests for EDIT's text buffer and syntax highlighting (apps/edit/buffer.c and syntax.c), built for the host.

set(edit "${PROJECT_SOURCE_DIR}/apps/edit")

dos64_add_unit_test(editor_tests SOURCES buffer_tests.cpp syntax_tests.cpp "${edit}/buffer.c" "${edit}/syntax.c"
                    LIBRARIES dos64_nls)
target_include_directories(editor_tests PRIVATE "${edit}")

# The double-byte tests read the DBCS.SYS the build makes.
add_dependencies(editor_tests dos64_dbcs_sys)
target_compile_definitions(editor_tests PRIVATE "DOS64_DBCS_SYS=\"${DOS64_DBCS_SYS}\""
                                           "DOS64_EDIT_SYNTAX=\"${edit}/syntax\"")