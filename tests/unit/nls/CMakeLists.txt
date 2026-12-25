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
#
# Unit tests for lib/nls.

dos64_add_unit_test(nls_tests SOURCES nls_tests.cpp console_tests.cpp country_tests.cpp dbcs_tests.cpp
                    dbcsfile_tests.cpp font_tests.cpp macencoding_tests.cpp normalize_tests.cpp
                    LIBRARIES dos64_nls dos64_nls_file)

# The country, DBCS and font tests read the COUNTRY.SYS, DBCS.SYS and DBCSFONT.SYS the build makes.
add_dependencies(nls_tests dos64_country_sys dos64_dbcs_sys dos64_dbcs_font)
target_compile_definitions(nls_tests PRIVATE "DOS64_COUNTRY_SYS=\"${DOS64_COUNTRY_SYS}\""
                                             "DOS64_DBCS_SYS=\"${DOS64_DBCS_SYS}\""
                                             "DOS64_DBCS_FONT=\"${DOS64_DBCS_FONT}\"")