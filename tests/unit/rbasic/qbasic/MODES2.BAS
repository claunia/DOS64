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
' SCREEN 1's COLOR and PALETTE, PALETTE and COLOR in the other modes as the VGA's registers show them,
' what a change of mode resets, pages and PCOPY, VIEW's border and CLS, and circles in the other modes.
DEFINT A-Z
DIM MD(8)
DATA 1,2,7,8,9,10,11,12,13
ON ERROR GOTO EH
FOR I = 0 TO 8: READ MD(I): NEXT
OPEN "C:\OUT\R2M.TXT" FOR OUTPUT AS #1
REM ---------- screen 1 colour and palette
SCREEN 1
FOR P = 0 TO 1: FOR B = 0 TO 17
E = 0: COLOR B, P: GOSUB AC: PRINT #1, "S1COLOR"; B; P; E; L$
NEXT: NEXT
COLOR 0, 1
FOR C = 0 TO 16
E = 0: PALETTE 1, C: GOSUB AC: PRINT #1, "S1PAL"; C; E; L$
NEXT
PALETTE
E = 0: COLOR , 0: PALETTE 2, 9: COLOR , 1: GOSUB AC: PRINT #1, "S1PALCOL"; E; L$
SCREEN 2
FOR C = 0 TO 16
E = 0: PALETTE 1, C: GOSUB AC: PRINT #1, "S2PAL"; C; E; L$
NEXT
SCREEN 7
FOR C = 0 TO 16
E = 0: PALETTE 1, C: GOSUB AC: PRINT #1, "S7PAL"; C; E; L$
NEXT
FOR C = 0 TO 16
E = 0: COLOR 1, C: GOSUB AC: PRINT #1, "S7COL"; C; E; L$
NEXT
SCREEN 9
FOR C = 0 TO 64 STEP 4
E = 0: COLOR 1, C: GOSUB AC: PRINT #1, "S9COL"; C; E; L$
NEXT
E = 0: COLOR 1, 7: GOSUB AC: PRINT #1, "S9COL"; 7; E; L$
SCREEN 10
FOR A = 0 TO 4: FOR C = 0 TO 9
E = 0: PALETTE A, C: GOSUB AC: PRINT #1, "S10PAL"; A; C; E; L$
NEXT: NEXT
REM ---------- what a switch of mode resets
FOR MI = 0 TO 8
M = MD(MI)
SCREEN 13: COLOR 2: PALETTE 1, 0
SCREEN M
PSET (0, 0): PRINT #1, "DEFCOL"; M; POINT(0, 0)
SCREEN M, , 1, 0: PSET (1, 1), 1: SCREEN 13: SCREEN M, , 1, 0: PRINT #1, "PGCLR"; M; POINT(1, 1)
SCREEN M, , 0, 0
E = 0: SCREEN M, , 1, 1: PRINT #1, "VP"; M; E
SCREEN M, , 0, 0
E = 0: SCREEN M, 0: PRINT #1, "CW0"; M; E
E = 0: SCREEN M, 1: PRINT #1, "CW1"; M; E
E = 0: PCOPY 0, 0: PRINT #1, "PCOPY00"; M; E
NEXT
REM ---------- pcopy and pages in SCREEN 7
SCREEN 7, , 0, 0: CLS
PSET (5, 5), 3: SCREEN 7, , 2, 0: PSET (6, 6), 4: PCOPY 2, 5: SCREEN 7, , 5, 0
PRINT #1, "PC7"; POINT(5, 5); POINT(6, 6)
SCREEN 7, , 5, 3: PRINT #1, "PC7B"; POINT(6, 6)
CLS: PRINT #1, "PC7C"; POINT(6, 6)
SCREEN 7, , 2, 0: PRINT #1, "PC7D"; POINT(6, 6)
SCREEN 7, , 3, 0: PSET (7, 7), 5: SCREEN 7, , 0, 0: CLS: SCREEN 7, , 3, 0: PRINT #1, "PC7E"; POINT(7, 7)
SCREEN 7, , 0, 0
E = 0: SCREEN , , 2: PRINT #1, "SCRNOMODE"; E; POINT(6, 6)
E = 0: SCREEN 9, , 1: PRINT #1, "S9AP"; E; POINT(6, 6)
SCREEN 9, , 0, 0
REM ---------- view clear and border
SCREEN 13
LINE (0, 0)-(60, 60), 4, BF
VIEW (10, 10)-(20, 20), 2, 3
PRINT #1, "VB"; POINT(-1, -1); POINT(0, 0)
CLS
VIEW
PRINT #1, "VCLS"; POINT(5, 5); POINT(9, 9); POINT(10, 10); POINT(15, 15); POINT(21, 21); POINT(22, 22)
VIEW SCREEN (30, 30)-(40, 40), , 6
PRINT #1, "VSB"; POINT(29, 29); POINT(30, 30); POINT(35, 35)
VIEW (0, 0)-(319, 199), 1, 2
PRINT #1, "VFULL"; POINT(0, 0); POINT(100, 100)
E = 0: VIEW (10, 10)-(320, 20): PRINT #1, "VERR"; E
E = 0: VIEW (20, 20)-(10, 10): PRINT #1, "VREV"; E; POINT(0); POINT(1)
E = 0: WINDOW (1, 1)-(1, 5): PRINT #1, "WERR"; E
E = 0: WINDOW (5, 5)-(1, 1): PRINT #1, "WREV"; E; PMAP(1, 0); PMAP(1, 1); PMAP(5, 0); PMAP(5, 1)
VIEW: WINDOW
REM ---------- circles in other modes
RESTORE CIRCM
DO
READ M, R!
IF M = 0 THEN EXIT DO
SCREEN M: CLS
CIRCLE (320, 100), R!, 1
PRINT #1, "CIRCM"; M; R!
X1 = 320 - R! - 2: X2 = 320 + R! + 2: Y1 = 0: Y2 = 199
IF M = 1 OR M = 13 OR M = 7 THEN CLS: CIRCLE (160, 100), R!, 1: X1 = 160 - R! - 2: X2 = 160 + R! + 2
IF X1 < 0 THEN X1 = 0
PRINT #1, "S CM": GOSUB DUMP
LOOP
SCREEN 0
CLOSE #1
SYSTEM
CIRCM:
DATA 2,7,2,33,2,99,2,150,2,20.5,8,61,9,7,9,33,9,99,9,130,9,20.5,10,47,12,33,12,99,12,95,11,57,1,45,1,77,0,0
AC:
L$ = "": D = INP(&H3DA)
FOR I = 0 TO 15: D = INP(&H3DA): OUT &H3C0, I OR &H20: L$ = L$ + STR$(INP(&H3C1)): NEXT
D = INP(&H3DA): OUT &H3C0, &H20
RETURN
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