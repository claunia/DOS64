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
' SCREEN 13: lines of every slope, styled boxes every way round, circles of many radii and aspects and their
' arcs, PAINT's corner cases, rounding of coordinates, GET and PUT at the edges, and DRAW's errors.
DEFINT A-Z
DIM SHARED A(3000)
ON ERROR GOTO EH
SCREEN 13
OPEN "C:\OUT\R2.TXT" FOR OUTPUT AS #1
REM ---------- lines
CLS
LINE (10, 30)-(4, 12), 1: LINE (60, 1)-(42, 26), 2: LINE (97, 3)-(91, 18), 3: LINE (121, 29)-(136, 6), 4
LINE (161, 2)-(173, 13), 1: LINE (202, 7)-(202, 17), 2: LINE (253, 1)-(266, 18), 3: LINE (283, 30)-(287, 20), 4
LINE (20, 51)-(30, 34), 1: LINE (58, 51)-(52, 34), 2: LINE (87, 34)-(97, 60), 3: LINE (124, 42)-(133, 37), 4
LINE (177, 36)-(178, 42), 1: LINE (217, 59)-(221, 38), 2: LINE (243, 51)-(258, 53), 3: LINE (286, 44)-(283, 50), 4
LINE (22, 68)-(18, 67), 1: LINE (59, 72)-(55, 87), 2: LINE (97, 79)-(104, 76), 3: LINE (134, 84)-(149, 80), 4
LINE (171, 75)-(167, 91), 1: LINE (205, 88)-(224, 73), 2: LINE (242, 84)-(249, 82), 3: LINE (295, 94)-(290, 89), 4
LINE (14, 108)-(19, 101), 1: LINE (43, 115)-(53, 104), 2: LINE (104, 109)-(84, 128), 3: LINE (135, 112)-(121, 129), 4
LINE (181, 101)-(184, 116), 1: LINE (218, 124)-(228, 125), 2: LINE (250, 109)-(262, 110), 3
LINE (299, 114)-(298, 124), 4
LINE (14, 134)-(26, 134), 1: LINE (70, 140)-(55, 154), 2: LINE (101, 134)-(81, 155), 3: LINE (142, 141)-(140, 150), 4
LINE (181, 158)-(174, 141), 1: LINE (222, 144)-(228, 153), 2: LINE (251, 132)-(270, 146), 3
LINE (291, 137)-(299, 135), 4
LINE (15, 166)-(6, 189), 1: LINE (49, 169)-(63, 172), 2: LINE (92, 177)-(109, 192), 3: LINE (135, 167)-(125, 179), 4
LINE (172, 182)-(168, 193), 1: LINE (204, 191)-(213, 192), 2: LINE (257, 173)-(262, 178), 3
LINE (291, 186)-(308, 177), 4
PRINT #1, "S LINES2": X1 = 0: Y1 = 0: X2 = 319: Y2 = 199: GOSUB DUMP
REM ---------- styles
CLS
LINE (10, 5)-(0, 15), 1, B, &HE000: LINE (20, 15)-(30, 5), 2, B, &HE000: LINE (50, 15)-(40, 5), 3, B, &HE000
LINE (60, 5)-(75, 12), 4, B, &H8001: LINE (80, 5)-(80, 15), 5, B, &HE000
LINE (90, 5)-(100, 5), 6, , &HE000: LINE -(100, 15), 6, , &HE000
LINE (110, 15)-(110, 5), 7, , &HE000: LINE (120, 5)-(120, 15), 8, , &HE000
LINE (140, 15)-(130, 5), 9, , &HE000: LINE (150, 15)-(160, 5), 10, , &HE000
LINE (170, 5)-(185, 5), 11, , &HE000: LINE (185, 7)-(170, 7), 12, , &HE000
LINE (170, 9)-(185, 15), 13, , &HE000: LINE (185, 9)-(170, 15), 14, , &HE000
PRINT #1, "S STYLE2": X1 = 0: Y1 = 0: X2 = 190: Y2 = 16: GOSUB DUMP
REM ---------- circles
RESTORE CIRC
DO
READ R!, AQ!, S!, EA!, F
IF F = 0 THEN EXIT DO
CLS
E = 0
IF F = 1 THEN CIRCLE (160, 100), R!, 15
IF F = 2 THEN CIRCLE (160, 100), R!, 15, , , AQ!
IF F = 3 THEN CIRCLE (160, 100), R!, 15, S!, EA!
IF F = 4 THEN CIRCLE (160, 100), R!, 15, S!, EA!, AQ!
PRINT #1, "CIRC"; R!; AQ!; S!; EA!; F; "E"; E; "CUR"; POINT(0); POINT(1)
A! = AQ!: IF F = 1 OR F = 3 THEN A! = 5 / 6
RX = R! + 2: RY = R! * A! + 2: IF A! > 1 THEN RX = R! / A! + 2: RY = R! + 2
X1 = 160 - RX: X2 = 160 + RX: Y1 = 100 - RY: Y2 = 100 + RY
IF X1 < 0 THEN X1 = 0
IF Y1 < 0 THEN Y1 = 0
IF X2 > 319 THEN X2 = 319
IF Y2 > 199 THEN Y2 = 199
PRINT #1, "S C": GOSUB DUMP
LOOP
REM ---------- paint
CLS
LINE (5, 5)-(60, 40), 2, B: PAINT (20, 20), 4, 2
LINE (70, 5)-(130, 40), 6, B: LINE (80, 5)-(80, 30), 6: LINE (90, 15)-(90, 40), 6: LINE (100, 5)-(100, 30), 6
LINE (110, 15)-(110, 40), 6: LINE (120, 5)-(120, 30), 6: CIRCLE (85, 20), 3, 6: PSET (95, 10), 9
PAINT (75, 10), 7, 6
LINE (140, 5)-(190, 40), 1, B: LINE (150, 10)-(180, 35), 9, BF: PAINT (145, 8), 3, 1
PAINT (140, 5), 5, 1
LINE (200, 5)-(240, 40), 1, B: LINE (205, 10)-(235, 35), 3, BF: LINE (215, 15)-(225, 25), 8, BF: PAINT (220, 20), 3, 1
LINE (250, 5)-(300, 40), 1, B: CIRCLE (275, 22), 10, 1: PAINT (252, 7), 12, 1
LINE (5, 50)-(60, 90), 2, B: PAINT (20, 60), CHR$(1) + CHR$(2), 2: PAINT (30, 70), CHR$(1) + CHR$(2), 2
LINE (70, 50)-(130, 90), 2, B: LINE (80, 60)-(120, 80), 5, BF
E = 0: PAINT (75, 55), CHR$(5) + CHR$(6), 2, CHR$(5): PRINT #1, "EBG"; E
LINE (140, 50)-(200, 90), 2, B: LINE (150, 60)-(190, 80), 5, BF
E = 0: PAINT (145, 55), CHR$(5) + CHR$(6), 2: PRINT #1, "EBG2"; E
E = 0: PAINT (5, 95), "", 2: PRINT #1, "EEMPTY"; E
E = 0: PAINT (5, 95), STRING$(65, 1), 2: PRINT #1, "E65"; E
E = 0: PAINT (5, 95), STRING$(64, 0), 2: PRINT #1, "E64"; E
E = 0: PAINT (5, 95), CHR$(1) + CHR$(1), 2, CHR$(1): PRINT #1, "EBG3"; E
E = 0: PAINT (5, 95), CHR$(1) + CHR$(2), 2, CHR$(1): PRINT #1, "EBG4"; E
VIEW (210, 50)-(260, 90): PAINT (5, 5), 4: VIEW
LINE (270, 50)-(310, 90), 3, B: LINE (280, 50)-(280, 90), 3: PAINT (275, 70), 9, 3: PAINT (275, 70), 11, 3
PRINT #1, "S PAINT2": X1 = 0: Y1 = 0: X2 = 319: Y2 = 99: GOSUB DUMP
REM ---------- rounding
CLS
WINDOW SCREEN (0, 0)-(638, 398)
FOR I = -3 TO 9
PSET (I, I), 1: PRINT #1, "RW"; I; POINT(0); POINT(1); PMAP(I, 0); PMAP(I, 1)
NEXT
WINDOW
FOR I = -3 TO 9
X! = I / 2 + 20: PSET (X!, X!), 1: PRINT #1, "RP"; X!; POINT(0); POINT(1); POINT(2); POINT(3)
NEXT
PRINT #1, "PTF"; POINT(20.4, 20.4); POINT(20.6, 20.6); POINT(-.4, 0); POINT(-.6, 0)
WINDOW (0, 0)-(3, 3)
PRINT #1, "PMW"; PMAP(1, 0); PMAP(1, 1); PMAP(1.5, 0); PMAP(1.5, 1); PMAP(.5, 0); PMAP(.5, 1)
PRINT #1, "PMV"; PMAP(1, 2); PMAP(1, 3); PMAP(2, 2); PMAP(2, 3); PMAP(1000, 2)
WINDOW (0, 0)-(5, 5): LINE (1, 1)-(4, 3), 2: CIRCLE (2.5, 2.5), 1, 3: CIRCLE (2.5, 2.5), 1.5, 4, , , 1
DRAW "BM5,5 C5 R10 D3": PRINT #1, "DRWCUR"; POINT(0); POINT(1); POINT(2); POINT(3)
WINDOW
PRINT #1, "S ROUND": X1 = 0: Y1 = 0: X2 = 319: Y2 = 199: GOSUB DUMP
REM ---------- get edges
CLS
FOR X = 0 TO 7: PSET (X, 0), X + 1: PSET (319 - X, 0), X + 9: NEXT
L$ = "": FOR I = 0 TO 8: A(I) = 0: NEXT
E = 0: GET (316, 0)-(321, 0), A: FOR I = 0 TO 8: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GEDGE"; E; L$
L$ = "": FOR I = 0 TO 8: A(I) = 0: NEXT
E = 0: GET (-1, 0)-(2, 0), A: FOR I = 0 TO 8: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GNEG"; E; L$
L$ = "": FOR I = 0 TO 8: A(I) = 0: NEXT
E = 0: GET (4, 1)-(1, 0), A: FOR I = 0 TO 8: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GREV"; E; L$
L$ = "": FOR I = 0 TO 8: A(I) = 0: NEXT
E = 0: GET (0, 0)-(3, 0), A(2): FOR I = 0 TO 8: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GIDX"; E; L$
VIEW (100, 100)-(150, 150)
L$ = "": FOR I = 0 TO 8: A(I) = 0: NEXT
PSET (0, 0), 7: PSET (1, 0), 8
E = 0: GET (0, 0)-(3, 0), A: FOR I = 0 TO 8: L$ = L$ + " " + HEX$(A(I)): NEXT: PRINT #1, "GVIEW"; E; L$
E = 0: PUT (48, 10), A: PRINT #1, "PVIEW"; E
E = 0: PUT (-2, 10), A: PRINT #1, "PVIEWN"; E
E = 0: PUT (10, 10), A: PRINT #1, "PVIEWOK"; E
E = 0: GET (45, 0)-(55, 0), A: PRINT #1, "GVIEWX"; E
VIEW
E = 0: GET (0, 0)-(3, 0), A: PUT (316, 5), A: PRINT #1, "PFIT"; E
E = 0: PUT (317, 5), A: PRINT #1, "PNOFIT"; E
E = 0: PUT (0, 199), A: PRINT #1, "PFITY"; E
E = 0: PUT (0, 0), A, PSET: PUT (0, 1), A(0), PRESET: PRINT #1, "PACT"; E
PRINT #1, "S GETEDGE": X1 = 0: Y1 = 0: X2 = 319: Y2 = 12: GOSUB DUMP
REM ---------- draw errors
RESTORE DRW
FOR I = 0 TO 13
READ D$
E = 0: DRAW D$: PRINT #1, "DRAWE "; D$; E; POINT(0); POINT(1)
NEXT
DRW:
DATA "BM10,10","TA400","TA-360","TA360","A4","Z","S256","S255","C256","C255","M5","BM+400,0","P1","X"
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
CIRC:
DATA 3, 0, 0, 0, 1
DATA 7, 0, 0, 0, 1
DATA 33, 0, 0, 0, 1
DATA 50, 0, 0, 0, 1
DATA 70, 0, 0, 0, 1
DATA 99, 0, 0, 0, 1
DATA 20.5, 0, 0, 0, 1
DATA 20.4, 0, 0, 0, 1
DATA 0.6, 0, 0, 0, 1
DATA 1.5, 0, 0, 0, 1
DATA 2, 0, 0, 0, 1
DATA 4, 0, 0, 0, 1
DATA 11, 0, 0, 0, 1
DATA 26, 0, 0, 0, 1
DATA 40, 0.3, 0, 0, 2
DATA 40, 0.45, 0, 0, 2
DATA 40, 0.55, 0, 0, 2
DATA 40, 0.7, 0, 0, 2
DATA 40, 0.9, 0, 0, 2
DATA 40, 1, 0, 0, 2
DATA 40, 1.1, 0, 0, 2
DATA 40, 1.5, 0, 0, 2
DATA 40, 2.5, 0, 0, 2
DATA 40, 3, 0, 0, 2
DATA 40, 0.8333333, 0, 0, 2
DATA 30, 0.5, 0, 0, 2
DATA 37, 0.75, 0, 0, 2
DATA 45, 0.6, 0, 0, 2
DATA 25, 0.65, 0, 0, 2
DATA 60, 0.95, 0, 0, 2
DATA 33, 1.25, 0, 0, 2
DATA 47, 2, 0, 0, 2
DATA 80, 0.62, 0, 0, 2
DATA 90, 1.07, 0, 0, 2
DATA 55, 1.9, 0, 0, 2
DATA 15, 4, 0, 0, 2
DATA 60, 0.4166667, 0, 0, 2
DATA 60, 0.7291667, 0, 0, 2
DATA 40, 0, 0.3, 5.9, 3
DATA 40, 0, 5.9, 0.3, 3
DATA 40, 0, -0.3, -5.9, 3
DATA 40, 0, 1, 1, 3
DATA 40, 0, 0, 6.2832, 3
DATA 40, 0, 0, 0, 3
DATA 40, 0, 2, 4, 3
DATA 40, 0, -2, -4, 3
DATA 40, 0, 3.9, 0.8, 3
DATA 40, 0, -0.8, -2.4, 3
DATA 40, 0, 0.785398, 2.356194, 3
DATA 40, 0, 0.1, 0.2, 3
DATA 40, 0, 6.2, 0.05, 3
DATA 40, 0, -6.28, -0.001, 3
DATA 40, 0, 4.712389, 1.570796, 3
DATA 40, 0, 7, 1, 3
DATA 40, 0, 1, -7, 3
DATA 40, 0, -1, 6.2831, 3
DATA 40, 0, -3.14159, -3.1416, 3
DATA 40, 0, 5.5, 5.4, 3
DATA 40, 2, 0.5, 3.5, 4
DATA 40, 1.7, -1, -4, 4
DATA 40, 0.4, -0.2, -1.3, 4
DATA 40, 1.3, 2.5, 0.7, 4
DATA 0, 0, 0, 0, 0