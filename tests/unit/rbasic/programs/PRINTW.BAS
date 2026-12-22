' SPDX-License-Identifier: GPL-3.0-or-later
'
' This file is part of DOS64.
' Copyright (c) 2026 Natalia Portillo.
'
' This program is free software: you can redistribute it and/or modify
' it under the terms of the GNU General Public License as published by
' the Free Software Foundation, either version 3 of the License, or
' (at your option) any later version.
'
' This program is distributed in the hope that it will be useful, but
' WITHOUT ANY WARRANTY; without even the implied warranty of
' MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
' General Public License for more details.
'
' You should have received a copy of the GNU General Public License
' along with this program. If not, see <https://www.gnu.org/licenses/>.
'
' PRINT at the end of a line: items that do not fit, wrapping, TAB and SPC past the width
PRINT STRING$(80, "x")
PRINT "after 80"
PRINT STRING$(74, "-"); 12345
PRINT STRING$(73, "-"); 12345
PRINT STRING$(79, "-"); "ab"
PRINT STRING$(5, "-"); STRING$(85, "y")
PRINT "z"
PRINT STRING$(77, "-"); -1
PRINT 1, 2, 3, 4, 5;
PRINT "x"
PRINT TAB(80); "e"
PRINT TAB(81); "f"
PRINT SPC(85); "g"
PRINT TAB(-3); "h"
PRINT "ab"; TAB(2); "c"
PRINT STRING$(60, "-"), "y"
PRINT STRING$(56, "-"), "w"