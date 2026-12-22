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
' STEP in LINE's and GET's second pair, and the graphics cursor after LINE, GET and PUT: C:\OUT\FIX1.TXT.
DEFINT A-Z
DIM A(2000)
ON ERROR GOTO EH
OPEN "C:\OUT\FIX1.TXT" FOR OUTPUT AS #1
SCREEN 13
T$ = "T1": PSET (5, 5), 1: LINE (100, 100)-STEP(10, 10), 4: GOSUB CUR
PRINT #1, " P"; POINT(110, 110); POINT(105, 105); POINT(15, 15); POINT(10, 10)
CLS
T$ = "T2": PSET (5, 5), 1: LINE STEP(10, 10)-STEP(5, 5), 4: GOSUB CUR
PRINT #1, " P"; POINT(15, 15); POINT(20, 20); POINT(10, 10); POINT(17, 17); POINT(12, 12)
CLS
T$ = "T3B": PSET (5, 5), 1: LINE (100, 100)-STEP(10, 20), 4, B: GOSUB CUR
PRINT #1, " P"; POINT(110, 120); POINT(110, 100); POINT(15, 25); POINT(100, 120)
CLS
T$ = "T4BF": PSET (5, 5), 1: LINE (100, 100)-STEP(10, 20), 4, BF: GOSUB CUR
PRINT #1, " P"; POINT(110, 120); POINT(105, 110); POINT(15, 25); POINT(111, 121)
CLS
T$ = "T5": PSET (5, 5), 1: LINE -STEP(10, 10), 4: GOSUB CUR
PRINT #1, " P"; POINT(15, 15)
CLS
T$ = "T5B": PSET (5, 5), 1: LINE (100, 100)-STEP(-10, -20), 4, B: GOSUB CUR
PRINT #1, " P"; POINT(90, 80); POINT(15, 25)
CLS
T$ = "T6GET": PSET (5, 5), 1: GET (100, 100)-STEP(10, 20), A: GOSUB CUR
PRINT #1, " H"; A(0); A(1)
T$ = "T7GET": PSET (5, 5), 1: GET STEP(10, 10)-STEP(5, 7), A: GOSUB CUR
PRINT #1, " H"; A(0); A(1)
T$ = "T8GET": PSET (5, 5), 1: GET (20, 20)-(30, 33), A: GOSUB CUR
PRINT #1, " H"; A(0); A(1)
T$ = "T8PUT": PSET (5, 5), 1: PUT (40, 40), A, PSET: GOSUB CUR
T$ = "T8PUTS": PSET (5, 5), 1: PUT STEP(40, 40), A, PSET: GOSUB CUR
CLS
WINDOW SCREEN (0, 0)-(159, 99)
T$ = "T9WIN": PSET (5, 5), 1: LINE (50, 50)-STEP(5, 5), 4: GOSUB CUR
PRINT #1, " P"; POINT(55, 55); POINT(10, 10)
T$ = "T9WGET": PSET (5, 5), 1: GET (20, 20)-STEP(5, 6), A: GOSUB CUR
PRINT #1, " H"; A(0); A(1)
WINDOW
CLS
VIEW (10, 10)-(200, 150)
T$ = "T10VIEW": PSET (5, 5), 1: LINE (50, 50)-STEP(5, 5), 4: GOSUB CUR
PRINT #1, " P"; POINT(55, 55); POINT(10, 10)
T$ = "T10VGET": PSET (5, 5), 1: GET (20, 20)-STEP(5, 6), A: GOSUB CUR
PRINT #1, " H"; A(0); A(1)
VIEW
SCREEN 12
T$ = "T11": PSET (5, 5), 1: LINE (100, 100)-STEP(10, 10), 4: GOSUB CUR
T$ = "T11GET": PSET (5, 5), 1: GET (100, 100)-STEP(10, 20), A: GOSUB CUR
PRINT #1, " H"; A(0); A(1)
CLOSE #1
SCREEN 0
PRINT "DONE1"
SYSTEM
CUR:
PRINT #1, T$; POINT(0); POINT(1); POINT(2); POINT(3);
RETURN
EH:
PRINT #1, T$; " ERR"; ERR; ERL
RESUME NEXT