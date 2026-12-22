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
' SCREEN 0's size after a graphics mode, CLS's numbers, the function keys' line in SCREEN 13, and COLOR and
' LOCATE's arguments in the graphics modes.
DEFINT A-Z
DECLARE SUB TEXTSIZE ()
DECLARE SUB CELL (R, C, CH)
COMMON SHARED E
ON ERROR GOTO EH
OPEN "C:\OUT\SCREEN7.TXT" FOR OUTPUT AS #1
WIDTH 40: SCREEN 13: SCREEN 0: TEXTSIZE
WIDTH 40: SCREEN 12: SCREEN 0: TEXTSIZE
WIDTH 80, 43: SCREEN 9: TEXTSIZE: SCREEN 0: TEXTSIZE
WIDTH 80, 25
E = 0: CLS -2: PRINT #1, "CLSM2"; E
E = 0: CLS 32767: PRINT #1, "CLSBIG"; E
SCREEN 13: LINE (0, 0)-(319, 199), 2, BF: KEY 1, "ab": KEY 2, "": KEY ON
PRINT #1, "KEYPIX"
FOR Y = 192 TO 199: L$ = "": FOR X = 0 TO 23: L$ = L$ + HEX$(POINT(X, Y)): NEXT: PRINT #1, L$: NEXT
E = 0
PRINT #1, "KS"; SCREEN(25, 1); SCREEN(25, 1, 1); SCREEN(25, 2); SCREEN(25, 2, 1); SCREEN(25, 4); SCREEN(25, 4, 1);
PRINT #1, SCREEN(25, 8); SCREEN(25, 8, 1); E
COLOR 5: KEY OFF: KEY ON
PRINT #1, "KEYPIX5"
FOR Y = 192 TO 199: L$ = "": FOR X = 0 TO 23: L$ = L$ + HEX$(POINT(X, Y)): NEXT: PRINT #1, L$: NEXT
KEY OFF
PRINT #1, "KEYOFFPIX"
FOR Y = 192 TO 199: L$ = "": FOR X = 0 TO 23: L$ = L$ + HEX$(POINT(X, Y)): NEXT: PRINT #1, L$: NEXT
E = 0: LOCATE , , 1: PRINT #1, "LCUR"; E
E = 0: LOCATE , , 0, 3, 4: PRINT #1, "LCUR2"; E
E = 0: COLOR 1, 2, 3: PRINT #1, "C3"; E
E = 0: COLOR: PRINT #1, "C0"; E
SCREEN 1: E = 0: COLOR , , 1: PRINT #1, "C1B"; E
SCREEN 12: E = 0: COLOR 1, 2: PRINT #1, "C12"; E
SCREEN 0
CLOSE #1
SYSTEM
EH:
E = ERR: RESUME NEXT

SUB TEXTSIZE
R = 0: C = 0
FOR I = 1 TO 61: E = 0: LOCATE I, 1: IF E = 0 THEN R = I
NEXT
FOR I = 1 TO 81: E = 0: LOCATE 1, I: IF E = 0 THEN C = I
NEXT
DEF SEG = 0: BM = PEEK(&H449): DEF SEG
PRINT #1, "TEXT"; R; C; BM
END SUB