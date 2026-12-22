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
' DIM with bounds and TO, LBOUND and UBOUND, implicit arrays
DIM a(10), b(1 TO 5, -2 TO 2) AS INTEGER
FOR i = 0 TO 10: a(i) = i * i: NEXT
PRINT a(0); a(5); a(10)
FOR i = 1 TO 5: FOR j = -2 TO 2: b(i, j) = i * 10 + j: NEXT j, i
PRINT b(1, -2); b(3, 0); b(5, 2)
PRINT LBOUND(a); UBOUND(a); LBOUND(b, 1); UBOUND(b, 1); LBOUND(b, 2); UBOUND(b, 2)
c(3) = 7: PRINT c(3); LBOUND(c); UBOUND(c)
d$(2) = "two": PRINT d$(2); LEN(d$(1))
DIM s(3) AS STRING
s(0) = "x": s(3) = s(0) + "y": PRINT s(0); s(3)
DIM e(2, 3)
e(2, 3) = 5: PRINT e(2, 3); UBOUND(e, 1); UBOUND(e, 2)
DIM l&(-5 TO -1)
l&(-5) = 123456: PRINT l&(-5); LBOUND(l&)
n = 4
DIM v(n)
v(4) = 44: PRINT v(4); UBOUND(v)
DIM q#(1 TO 3)
q#(2) = 1 / 3: PRINT q#(2)
DIM w!(2)
w!(1) = 1 / 3: PRINT w!(1)