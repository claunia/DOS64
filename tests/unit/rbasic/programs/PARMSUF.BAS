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
' A parameter with a suffix is not the variable of its name without one: x is x%, apart from x!
DEFINT A-Z
DECLARE SUB T (x!)
a! = 2.75
T a!
PRINT "after"; a!
b! = 1.5
x = INT(b!)
PRINT "module"; x; b!
SUB T (x!)
    x = INT(x!)
    PRINT "in sub"; x; x!
END SUB