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
' The same scenes in every graphics mode: lines and styles, circles and arcs, PAINT, DRAW, GET and PUT,
' VIEW and WINDOW, each read back with POINT into C:\OUT\G<mode>.TXT.
DEFINT A-Z
DIM SHARED A(3000)
DIM B(1)
DIM MD(8), NC(8), WD(8), HT(8)
DATA 1,2,7,8,9,10,11,12,13
DATA 4,2,16,16,16,4,2,16,256
DATA 320,640,320,640,640,640,640,640,320
DATA 200,200,200,200,350,350,480,480,200
DEF FNC (C) = 1 + ((C - 1) MOD (K - 1))
ON ERROR GOTO EH
FOR I = 0 TO 8: READ MD(I): NEXT
FOR I = 0 TO 8: READ NC(I): NEXT
FOR I = 0 TO 8: READ WD(I): NEXT
FOR I = 0 TO 8: READ HT(I): NEXT
FOR MI = 0 TO 8
M = MD(MI): K = NC(MI): W = WD(MI): H = HT(MI)
SCREEN M
OPEN "C:\OUT\G" + LTRIM$(STR$(M)) + ".TXT" FOR OUTPUT AS #1
PRINT #1, "MODE"; M
REM ---------- lines
CLS
LINE (0, 0)-(7, 3), FNC(1): LINE (10, 0)-(13, 7), FNC(2): LINE (27, 3)-(20, 0), FNC(3)
LINE (30, 0)-(38, 4), FNC(4): LINE (40, 4)-(48, 0), FNC(5): LINE (50, 7)-(53, 0), FNC(6)
LINE (60, 0)-(60, 5), FNC(7): LINE (70, 2)-(64, 2), FNC(8): LINE (80, 0)-(86, 6), FNC(9)
LINE (100, 0)-(90, 5), FNC(10): LINE (110, 1)-(102, 3), FNC(11): LINE (112, 0)-(119, 2), FNC(12)
LINE (120, 9)-(127, 0), FNC(13): LINE (130, 0)-(131, 9), FNC(14): LINE (140, 5)-(140, 5), FNC(15)
LINE (150, 0)-(165, 9), FNC(1): LINE (170, 9)-(185, 1), FNC(2)
PRINT #1, "S LINES": X1 = 0: Y1 = 0: X2 = 186: Y2 = 9: GOSUB DUMP
REM ---------- styles
CLS
LINE (0, 0)-(40, 0), FNC(15), , &HF0F0: LINE (0, 2)-(40, 2), FNC(14), , &H8421
LINE (0, 4)-(9, 4), FNC(13), , &HFF00: LINE -(20, 4), FNC(13), , &HFF00
LINE (0, 6)-(5, 6), FNC(12), , &HF0F0: LINE (0, 7)-(5, 7), FNC(12), , &HF0F0
LINE (40, 6)-(30, 6), FNC(11), , &HC000
LINE (0, 8)-(30, 20), FNC(10), , &HCCCC: LINE (30, 21)-(0, 30), FNC(9), , &HF00F
LINE (50, 0)-(70, 10), FNC(8), B, &HF0F0: LINE (80, 0)-(90, 10), FNC(7), BF, &HAAAA
LINE (110, 10)-(95, 0), FNC(6), B: LINE (120, 0)-(130, 10), FNC(5), B, &HE000
LINE (140, 10)-(150, 0), FNC(4), B, &HE000: LINE (160, 3)-(160, 3), FNC(3), B
LINE (165, 0)-(175, 0), FNC(2), B, &HAAAA: LINE (100, 20)-(110, 25), FNC(1), , 0
PRINT #1, "S STYLE": X1 = 0: Y1 = 0: X2 = 176: Y2 = 30: GOSUB DUMP
REM ---------- circles
CLS
CIRCLE (30, 30), 20, FNC(1): CIRCLE (80, 30), 20, FNC(2), , , .5: CIRCLE (130, 30), 10, FNC(3), , , 2
CIRCLE (30, 80), 20, FNC(4), 0, 1.5708: CIRCLE (80, 80), 20, FNC(5), -.5, -2
CIRCLE (180, 30), 0, FNC(7): CIRCLE (180, 60), 1, FNC(8): CIRCLE (220, 30), 5, FNC(9)
CIRCLE (180, 80), 15, FNC(10), 3, 1: CIRCLE (260, 40), 30, FNC(11), , , 1
CIRCLE (130, 80), 20, FNC(12), -6, -1: CIRCLE (220, 80), 12, FNC(13), , , .1
CIRCLE (280, 90), 12, FNC(14), , , 7
PRINT #1, "S CIRCLE": X1 = 0: Y1 = 0: X2 = 319: Y2 = 110: GOSUB DUMP
PRINT #1, "CUR"; POINT(0); POINT(1)
REM ---------- paint
CLS
LINE (10, 10)-(60, 40), FNC(2), B: PAINT (20, 20), FNC(4), FNC(2)
CIRCLE (100, 30), 20, FNC(3): PAINT (100, 30), FNC(5), FNC(3)
LINE (130, 5)-(130, 40), FNC(6): LINE -(170, 40), FNC(6): LINE -(170, 5), FNC(6)
LINE (140, 5)-(140, 30), FNC(6): LINE -(160, 30), FNC(6): LINE -(160, 5), FNC(6)
LINE (130, 5)-(140, 5), FNC(6): LINE (160, 5)-(170, 5), FNC(6): PSET (150, 20), FNC(9): PAINT (135, 20), FNC(7), FNC(6)
LINE (180, 5)-(220, 40), FNC(1), B: LINE (185, 10)-(215, 35), FNC(8), BF: PAINT (182, 7), FNC(8)
LINE (230, 5)-(270, 40), FNC(1), B: PAINT (250, 20), FNC(1)
PRINT #1, "CUR"; POINT(0); POINT(1)
T$ = CHR$(&H81) + CHR$(&H42) + CHR$(&H24) + CHR$(&H18)
LINE (10, 50)-(60, 90), FNC(2), B: PAINT (20, 60), T$, FNC(2)
U$ = CHR$(&HF) + CHR$(&H33) + CHR$(&H55) + CHR$(&HAA) + CHR$(&HF0) + CHR$(&HCC) + CHR$(&H1) + CHR$(&H80)
CIRCLE (100, 70), 20, FNC(3): PAINT (100, 70), U$, FNC(3)
E = 0: LINE (130, 50)-(170, 90), FNC(1), B: PAINT (150, 70), CHR$(&H55), FNC(1), CHR$(0): PRINT #1, "E"; E
E = 0: LINE (180, 50)-(220, 90), FNC(1), B: PAINT (200, 70), CHR$(&H11) + CHR$(&H22) + CHR$(&H44), FNC(1)
PRINT #1, "E"; E
PRINT #1, "S PAINT": X1 = 0: Y1 = 0: X2 = 271: Y2 = 91: GOSUB DUMP
REM ---------- draw
CLS
DRAW "BM10,10 C" + STR$(FNC(1)) + " R10 D10 L10 U10"
DRAW "BM30,10 C" + STR$(FNC(2)) + " E5 F5 G5 H5"
DRAW "BM60,20 C" + STR$(FNC(3)) + " NU10 NR10 ND10 NL10 NE5 NF5 NG5 NH5"
DRAW "BM90,20 C" + STR$(FNC(4)) + " A1 U10 A2 R5 A3 U5 A0 U3"
DRAW "BM120,20 C" + STR$(FNC(5)) + " TA45 U10 TA-30 R10 TA0"
DRAW "BM150,20 S8 C" + STR$(FNC(6)) + " U4 R4 S4 U4 S1 R4 S4"
DRAW "BM10,50 C" + STR$(FNC(7)) + " M+10,+5 M-3,8 M40,60"
DRAW "BM60,50 C" + STR$(FNC(8)) + " U10R10D10L10 BM+5,-5 P" + STR$(FNC(9)) + "," + STR$(FNC(8))
S$ = "U5R5": N = 7
DRAW "BM90,60 C" + STR$(FNC(10)) + " X" + VARPTR$(S$) + " D=" + VARPTR$(N) + ";"
DRAW "BM180,20 C" + STR$(FNC(11)) + " U R D L B U"
DRAW "BM200,40 C" + STR$(FNC(12)) + " TA20 U20 TA200 BU20 TA0 ;; r 3"
DRAW "BM230,40 S3 C" + STR$(FNC(13)) + " U5 E3 S5 R3"
DRAW "BM260,40 TA10 S2 C" + STR$(FNC(14)) + " U10 TA0 S4"
PRINT #1, "CUR"; POINT(0); POINT(1)
PRINT #1, "S DRAW": X1 = 0: Y1 = 0: X2 = 280: Y2 = 70: GOSUB DUMP
REM ---------- get and put
CLS
FOR Y = 0 TO 2: FOR X = 0 TO 6: PSET (X, Y), FNC(X + Y * 7 + 1): NEXT: NEXT
FOR I = 0 TO 40: A(I) = 0: NEXT
GET (0, 0)-(6, 2), A
L$ = "": FOR I = 0 TO 20: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GET7x3"; L$
FOR I = 0 TO 40: A(I) = 0: NEXT
GET (0, 0)-(8, 1), A
L$ = "": FOR I = 0 TO 20: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GET9x2"; L$
FOR I = 0 TO 40: A(I) = 0: NEXT
GET (2, 1)-(2, 1), A
L$ = "": FOR I = 0 TO 8: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GET1x1"; L$
GET (0, 0)-(6, 2), A
FOR J = 0 TO 4
LINE (J * 10, 10)-(J * 10 + 3, 14), FNC(3), BF: LINE (J * 10 + 4, 10)-(J * 10 + 8, 14), FNC(10), BF
NEXT
PUT (0, 11), A, PSET: PUT (10, 11), A, PRESET: PUT (20, 11), A, AND: PUT (30, 11), A, OR: PUT (40, 11), A
PUT (51, 11), A, XOR: PUT (51, 11), A
PRINT #1, "S PUT": X1 = 0: Y1 = 0: X2 = 59: Y2 = 15: GOSUB DUMP
PRINT #1, "CUR"; POINT(0); POINT(1)
E = 0: PUT (W - 3, 0), A: PRINT #1, "EPUTX"; E
E = 0: PUT (0, H - 2), A: PRINT #1, "EPUTY"; E
E = 0: PUT (-1, 0), A: PRINT #1, "EPUTN"; E
E = 0: GET (W - 3, 0)-(W, 2), A: PRINT #1, "EGETX"; E
E = 0: GET (0, 0)-(20, 20), B: PRINT #1, "EGETB"; E
E = 0: PUT (0, 0), B: PRINT #1, "EPUTB"; E
REM ---------- view and window
CLS
VIEW (20, 20)-(100, 80), FNC(1), FNC(2)
PRINT #1, "CUR"; POINT(0); POINT(1); POINT(2); POINT(3)
LINE (0, 0)-(200, 200), FNC(3): CIRCLE (40, 30), 50, FNC(4): PSET (-5, 5), FNC(5): PSET (5, 5), FNC(5)
PRINT #1, "PT"; POINT(5, 5); POINT(-5, 5); POINT(100, 5)
PAINT (70, 10), FNC(6), FNC(4)
VIEW SCREEN (120, 20)-(200, 80), , FNC(2)
LINE (0, 0)-(300, 200), FNC(3): PSET (125, 25), FNC(5)
PRINT #1, "PT"; POINT(125, 25); POINT(10, 10)
VIEW (220, 20)-(300, 80)
WINDOW (-1, -1)-(1, 1)
PRINT #1, "CUR"; POINT(0); POINT(1); POINT(2); POINT(3)
LINE (-1, -1)-(.5, 1), FNC(7): CIRCLE (0, 0), .5, FNC(8): PSET (.9, .9), FNC(9)
PRINT #1, "PM"; PMAP(0, 0); PMAP(.5, 0); PMAP(0, 1); PMAP(.5, 1); PMAP(40, 2); PMAP(20, 3); PMAP(0, 2); PMAP(0, 3)
PRINT #1, "PT"; POINT(.9, .9); POINT(-.99, -.99); POINT(0); POINT(1); POINT(2); POINT(3)
WINDOW SCREEN (-1, -1)-(1, 1)
LINE (-1, -1)-(.5, 1), FNC(10)
PRINT #1, "PM"; PMAP(0, 0); PMAP(.5, 0); PMAP(0, 1); PMAP(.5, 1); PMAP(40, 2); PMAP(20, 3)
PRINT #1, "CUR"; POINT(0); POINT(1); POINT(2); POINT(3)
WINDOW: VIEW
PRINT #1, "CUR"; POINT(0); POINT(1); POINT(2); POINT(3)
PRINT #1, "S VIEW": X1 = 0: Y1 = 0: X2 = 302: Y2 = 82: GOSUB DUMP
CLOSE #1
NEXT
SCREEN 0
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