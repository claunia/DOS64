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
' CALL ABSOLUTE: a routine that doubles its argument, the arguments' order, an expression passed in parentheses, an
' array's element, and the mouse driver's reset and position through INT 33h
DECLARE SUB LOADCODE (A$)
DEFINT A-Z
DIM SHARED c$
DIM v(5)
RESTORE dbl
LOADCODE c$
x = 21
DEF SEG = VARSEG(c$): CALL ABSOLUTE(x, SADD(c$)): DEF SEG
PRINT "DOUBLE"; x
y = 5
DEF SEG = VARSEG(c$): CALL ABSOLUTE((y), SADD(c$)): DEF SEG
PRINT "PAREN"; y
v(2) = 300
DEF SEG = VARSEG(c$): CALL ABSOLUTE(v(2), SADD(c$)): DEF SEG
PRINT "ELEMENT"; v(2)
RESTORE ord
LOADCODE c$
p = 100: q = 30
DEF SEG = VARSEG(c$): CALL ABSOLUTE(p, q, SADD(c$)): DEF SEG
PRINT "ORDER"; p; q
RESTORE mou
LOADCODE c$
ax = 0
DEF SEG = VARSEG(c$): CALL ABSOLUTE(ax, bx, cx, dx, SADD(c$)): DEF SEG
PRINT "RESET"; ax; bx
ax = 3
DEF SEG = VARSEG(c$): CALL ABSOLUTE(ax, bx, cx, dx, SADD(c$)): DEF SEG
PRINT "POSITION"; bx; cx; dx
ax = 4: cx = 100: dx = 40
DEF SEG = VARSEG(c$): CALL ABSOLUTE(ax, bx, cx, dx, SADD(c$)): DEF SEG
ax = 3
DEF SEG = VARSEG(c$): CALL ABSOLUTE(ax, bx, cx, dx, SADD(c$)): DEF SEG
PRINT "MOVED"; cx; dx
END
dbl:
DATA 85,137,229,139,94,6,139,7,1,192,137,7,93,202,2,0,-1
ord:
DATA 85,137,229,139,94,8,139,7,139,94,6,43,7,139,94,8,137,7,93,202,4,0,-1
mou:
DATA 85,137,229
DATA 139,94,12,139,7,80
DATA 139,94,10,139,15,81
DATA 139,94,8,139,15
DATA 139,94,6,139,23
DATA 91,88
DATA 205,51
DATA 83,139,94,12,137,7
DATA 139,94,8,137,15
DATA 139,94,6,137,23
DATA 88,139,94,10,137,7
DATA 93,202,8,0,-1
SUB LOADCODE (A$)
A$ = ""
DO
READ B
IF B < 0 THEN EXIT DO
A$ = A$ + CHR$(B)
LOOP
END SUB