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
' CLEAR: variables, records and fixed-length strings emptied, $STATIC arrays zeroed, dynamic ones erased, files
' closed, ON ERROR and the traps forgotten
'$DYNAMIC
DIM dy(5)
'$STATIC
DIM st(3)
DIM fx AS STRING * 4
TYPE t
    i AS INTEGER
    s AS STRING * 2
END TYPE
DIM r AS t
CONST k = 7
OPEN "C.DAT" FOR OUTPUT AS #1
st(1) = 5: dy(1) = 6: a = 5: b$ = "x": c% = 3: fx = "abcd": r.i = 4: r.s = "zz"
ON ERROR GOTO h
ON TIMER(1) GOSUB tm
TIMER ON
CLEAR
PRINT a; "["; b$; "]"; c%; ASC(fx); LEN(fx); st(1); r.i; ASC(r.s); k
ON ERROR GOTO h
e = 0: PRINT "file"; : PRINT #1, "x": PRINT e
e = 0: PRINT "dynamic"; : x = dy(1): PRINT e
e = 0: PRINT "ubound"; : x = UBOUND(dy): PRINT e
e = 0: PRINT "redim"; : REDIM dy(2): PRINT e; UBOUND(dy)
t! = TIMER: DO: LOOP UNTIL TIMER - t! > 1.5
PRINT "timer"; tc
e = 0: CLEAR , , 2000
PRINT "stack"; e; FRE(-2)
KILL "C.DAT"
END
h: e = ERR: RESUME NEXT
tm: tc = tc + 1: RETURN