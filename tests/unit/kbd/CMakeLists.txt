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
# Unit tests for lib/kbd.

dos64_add_unit_test(kbd_tests SOURCES keyfile_tests.cpp layout_tests.cpp scancode_tests.cpp LIBRARIES dos64_kbd)

# The key file tests read the KEYBOARD.SYS the build makes.
add_dependencies(kbd_tests dos64_keyboard_sys)
target_compile_definitions(kbd_tests PRIVATE "DOS64_KEYBOARD_SYS=\"${DOS64_KEYBOARD_SYS}\"")