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
' Static and dynamic arrays, REDIM and ERASE
DIM a(5)
a(2) = 9: ERASE a: PRINT a(2); UBOUND(a)
REDIM b(5)
b(1) = 3: PRINT b(1); UBOUND(b)
REDIM b(1 TO 8)
PRINT b(1); LBOUND(b); UBOUND(b)
ERASE b
REDIM b(2): PRINT UBOUND(b)
n = 3
DIM c(n)
c(3) = 1: PRINT c(3)
' $DYNAMIC
DIM d(4)
d(4) = 5: ERASE d
REDIM d(6): PRINT d(4); UBOUND(d)
' $STATIC
DIM e(2)
e(1) = 1: ERASE e: PRINT e(1)
DIM s$(2)
s$(1) = "x": ERASE s$: PRINT "["; s$(1); "]"
REDIM t$(3): t$(3) = "y": REDIM t$(3): PRINT "["; t$(3); "]"