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
' Where a GET or a PUT that fails leaves the graphics cursor, into C:\OUT\FIX5.TXT.
DEFINT A-Z
DIM A(2000), S(2)
ON ERROR GOTO EH
OPEN "C:\OUT\FIX5.TXT" FOR OUTPUT AS #1
SCREEN 13
T$ = "GETSMALL": PSET (5, 5), 1: GET (100, 100)-(120, 120), S: GOSUB CUR
T$ = "GETNEG": PSET (5, 5), 1: GET (-5, 100)-(120, 120), A: GOSUB CUR
T$ = "GETOK": PSET (5, 5), 1: GET (10, 10)-(30, 30), A: GOSUB CUR
T$ = "PUTOUT": PSET (5, 5), 1: PUT (310, 190), A: GOSUB CUR
T$ = "PUTNEG": PSET (5, 5), 1: PUT (-3, 10), A: GOSUB CUR
CLOSE #1
SCREEN 0
SYSTEM
CUR:
PRINT #1, T$; POINT(0); POINT(1); POINT(2); POINT(3)
RETURN
EH:
PRINT #1, T$; " ERR"; ERR;
RESUME NEXT