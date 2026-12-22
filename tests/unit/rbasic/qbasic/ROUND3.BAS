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
' Colours beyond a mode's, DRAW's moves, PUT beside a VIEW, lines cut by a VIEW, circles in a WINDOW, GET
' past the screen's edge, PMAP without a WINDOW, and VIEW SCREEN.
DEFINT A-Z
DIM SHARED A(3000)
ON ERROR GOTO EH
OPEN "C:\OUT\R3.TXT" FOR OUTPUT AS #1
SCREEN 13
E = 0: PSET (1, 1), 256: PRINT #1, "PS256"; E; POINT(1, 1)
E = 0: PSET (2, 1), -1: PRINT #1, "PSM1"; E; POINT(2, 1)
E = 0: PSET (3, 1), 255: PRINT #1, "PS255"; E; POINT(3, 1)
E = 0: LINE (4, 1)-(5, 1), 300: PRINT #1, "LN300"; E; POINT(4, 1)
E = 0: CIRCLE (50, 50), 5, 300: PRINT #1, "CI300"; E; POINT(55, 50)
E = 0: PAINT (50, 50), 300, 15: PRINT #1, "PA300"; E; POINT(50, 50)
E = 0: PAINT (50, 50), 3, 300: PRINT #1, "PAB300"; E; POINT(50, 50)
CLS
E = 0: DRAW "BM10,10 C256 R3": PRINT #1, "DC256"; E; POINT(11, 10)
E = 0: DRAW "BM10,12 C257 R3": PRINT #1, "DC257"; E; POINT(11, 12)
E = 0: DRAW "BM10,14 C-1 R3": PRINT #1, "DCM1"; E; POINT(11, 14)
E = 0: DRAW "BM100,100 TA90 M+10,+0": PRINT #1, "DMTA"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 TA0 S8 M+10,+0": PRINT #1, "DMS"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 S4 A1 M+10,+0": PRINT #1, "DMA"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 A0 S4 TA30 BU10": PRINT #1, "DTA30"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 TA30 BU10 BU10 BU10": PRINT #1, "DTA30X3"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 TA30 BU30": PRINT #1, "DTA30B"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 TA0 A1 TA0 BU10": PRINT #1, "DATA"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 TA10 A1 BU10": PRINT #1, "DATB"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 A1 TA10 BU10": PRINT #1, "DATC"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 TA0 A0 S7 BU3": PRINT #1, "DS7"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 S4 BE3 BR1": PRINT #1, "DE3"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 S6 BE3": PRINT #1, "DE3S6"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 S0 BU10": PRINT #1, "DS0"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 S4 U0": PRINT #1, "DU0"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 S4 BU-5": PRINT #1, "DUNEG"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 S4 B": PRINT #1, "DBEND"; E; POINT(0); POINT(1)
E = 0: DRAW "BM100,100 S4 M 5 , 6": PRINT #1, "DMSP"; E; POINT(0); POINT(1)
E = 0: DRAW "": PRINT #1, "DEMPTY"; E; POINT(0); POINT(1)
CLS
VIEW (100, 100)-(150, 150)
LINE (0, 0)-(3, 0), 9, BF: GET (0, 0)-(3, 0), A
E = 0: PUT (-2, 10), A, PSET: PRINT #1, "PUTL"; E
VIEW
PRINT #1, "PUTLP"; POINT(98, 110); POINT(99, 110); POINT(100, 110); POINT(101, 110)
CLS
LINE (10, 10)-(40, 40), 15, B: PAINT (20, 20), CHR$(3): PRINT #1, "PTILEDEF"; POINT(20, 20); POINT(5, 5); POINT(10, 10)
CLS
VIEW (100, 50)-(200, 150)
LINE (-37, -11)-(150, 73), 1: LINE (-37, -1)-(150, 93), 2, , &HF0F0: LINE (60, -20)-(-20, 60), 3
LINE (90, -30)-(130, 20), 4: LINE (-5, 5)-(110, 5), 5, , &HE000
VIEW
PRINT #1, "S CLIP": X1 = 90: Y1 = 40: X2 = 210: Y2 = 160: GOSUB DUMP
CLS
WINDOW (0, 0)-(100, 100): CIRCLE (50, 50), 20, 1: CIRCLE (50, 50), 10, 2, , , 2
PRINT #1, "WCUR"; POINT(0); POINT(1); POINT(2); POINT(3)
WINDOW
PRINT #1, "S WCIRC": X1 = 80: Y1 = 0: X2 = 240: Y2 = 199: GOSUB DUMP
CLS
PSET (0, 1), 5: PSET (318, 0), 6: PSET (319, 0), 7
E = 0: GET (318, 0)-(321, 0), A: L$ = "": FOR I = 0 TO 4: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GWRAP"; E; L$
E = 0: GET (318, 199)-(321, 199), A: PRINT #1, "GWRAPB"; E
E = 0: GET (0, 199)-(3, 200), A: PRINT #1, "GBOT"; E
PRINT #1, "PMN"; PMAP(2.5, 0); PMAP(3.5, 0); PMAP(2.5, 2); PMAP(2.5, 1); PMAP(3.5, 3)
E = 0: PRINT #1, "PM4"; PMAP(1, 4); E
VIEW SCREEN (100, 50)-(200, 150)
PRINT #1, "VSCUR"; POINT(0); POINT(1); POINT(2); POINT(3)
WINDOW (0, 0)-(10, 10): PSET (0, 10), 3: PSET (10, 0), 4: PRINT #1, "VSWIN"; POINT(0); POINT(1); PMAP(0, 0); PMAP(10, 1)
WINDOW
DRAW "BM0,0 C5 R5": DRAW "BM110,60 C6 R5"
VIEW (100, 50)-(200, 150)
PRINT #1, "VCUR"; POINT(0); POINT(1)
DRAW "BM0,0 C7 R5"
VIEW
PRINT #1, "S VSCR": X1 = 95: Y1 = 45: X2 = 205: Y2 = 155: GOSUB DUMP
SCREEN 12
CLS
E = 0: PSET (1, 1), 16: PRINT #1, "S12PS16"; E; POINT(1, 1)
E = 0: DRAW "BM10,10 C16 R3": PRINT #1, "S12DC16"; E; POINT(11, 10)
E = 0: DRAW "BM10,12 C17 R3": PRINT #1, "S12DC17"; E; POINT(11, 12)
SCREEN 1
E = 0: PSET (1, 1), 4: PRINT #1, "S1PS4"; E; POINT(1, 1)
E = 0: PSET (2, 1), 7: PRINT #1, "S1PS7"; E; POINT(2, 1)
E = 0: PRESET (2, 1): PRINT #1, "S1PRESET"; E; POINT(2, 1)
COLOR 2, 0
E = 0: PSET (3, 1): PRESET (4, 1), 3: PRINT #1, "S1COL"; E; POINT(3, 1); POINT(4, 1)
SCREEN 7
COLOR 4, 2
PSET (3, 1): PRESET (3, 2): PRINT #1, "S7COL"; POINT(3, 1); POINT(3, 2)
LINE (10, 10)-(20, 20), , B: PRINT #1, "S7LINE"; POINT(10, 10)
CIRCLE (50, 50), 5: PRINT #1, "S7CIRC"; POINT(55, 50)
LINE (60, 60)-(70, 70), 1, B: PAINT (65, 65): PRINT #1, "S7PAINT"; POINT(65, 65)
PAINT (65, 65), 2: PRINT #1, "S7PAINT2"; POINT(65, 65); POINT(60, 60)
DRAW "BM80,80 R3": PRINT #1, "S7DRAW"; POINT(81, 80)
SCREEN 0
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