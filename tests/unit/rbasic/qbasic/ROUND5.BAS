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
' DRAW and PUT in a VIEW.
DEFINT A-Z
DIM A(100)
ON ERROR GOTO EH
OPEN "C:\OUT\R5.TXT" FOR OUTPUT AS #1
SCREEN 13
VIEW (100, 50)-(200, 150)
PRINT #1, "C0"; POINT(0); POINT(1)
DRAW "C5 R5": PRINT #1, "C1"; POINT(0); POINT(1)
DRAW "BM10,10 C6 R5": PRINT #1, "C2"; POINT(0); POINT(1)
DRAW "C7 R5": PRINT #1, "C3"; POINT(0); POINT(1)
PSET STEP(0, 1), 8: PRINT #1, "C4"; POINT(0); POINT(1)
DRAW "C9 D5": PRINT #1, "C5"; POINT(0); POINT(1)
DRAW "BM-20,5 C10 R30": PRINT #1, "C6"; POINT(0); POINT(1)
LINE (0, 0)-(3, 0), 11, BF: GET (0, 0)-(3, 0), A
E = 0: PUT (10, -2), A, PSET: PRINT #1, "PUTU"; E
E = 0: PUT (10, 99), A, PSET: PRINT #1, "PUTD"; E
VIEW
PRINT #1, "S V": X1 = 70: Y1 = 40: X2 = 220: Y2 = 80: GOSUB DUMP
CLOSE #1
SYSTEM
DUMP:
VIEW: WINDOW
PRINT #1, "R"; X1; Y1; X2; Y2
FOR Y = Y1 TO Y2
L$ = "": C = POINT(X1, Y): N = 0
FOR X = X1 TO X2
P = POINT(X, Y)
IF P = C THEN N = N + 1 ELSE L$ = L$ + STR$(C) + STR$(N): C = P: N = 1
NEXT
PRINT #1, L$ + STR$(C) + STR$(N)
NEXT
RETURN
EH:
E = ERR: RESUME NEXT