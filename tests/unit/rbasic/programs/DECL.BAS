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
' DECLARE, calls without CALL, and the DEFtypes a procedure keeps
DECLARE SUB show (a%, b$)
DECLARE FUNCTION twice% (n%)
DEFINT A-Z
show 3, "x"
PRINT twice(21)
x# = 2.5
CALL show(CINT(x#), "y")
PRINT 7 / 2
SUB show (a, b$)
    c = 2.5
    PRINT a; b$; c
END SUB
FUNCTION twice (n)
    twice = n * 2
END FUNCTION