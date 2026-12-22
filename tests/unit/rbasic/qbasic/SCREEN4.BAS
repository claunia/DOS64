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
' The last of SCREEN 0 and the graphics modes: LOCATE on the last row with KEY ON, the cursor keys at the
' edges, KEY's numbers, the text pages and their cursors, the text size SCREEN carries, SCREEN(row, col, 1).
DEFINT A-Z
DECLARE SUB DUMP (N$)
DECLARE SUB TEXTSIZE ()
COMMON SHARED NR, NC, E
ON ERROR GOTO EH
OPEN "C:\OUT\SCREEN4.TXT" FOR OUTPUT AS #1
NR = 25: NC = 80
CLS: KEY ON: E = 0: LOCATE 25, 1: PRINT #1, "KON25"; E: E = 0: LOCATE 24, 1: PRINT #1, "KON24"; E: KEY OFF
E = 0: LOCATE 25, 1: PRINT #1, "KOFF25"; E
CLS: LOCATE 5, 80: PRINT CHR$(28); "A";: LOCATE 24, 80: PRINT CHR$(28); "B";: DUMP "RIGHT80"
VIEW PRINT: LOCATE 25, 80: PRINT CHR$(28); "C";: DUMP "RIGHT2580"
VIEW PRINT 1 TO 24: CLS: LOCATE 1, 1: PRINT CHR$(29); "D";: DUMP "LEFT11"
FOR K = 26 TO 33: E = 0: KEY K, CHR$(0) + CHR$(16): PRINT #1, "K"; K; E: NEXT
E = 0: KEY 30, "": PRINT #1, "K30E"; E
' SCREEN 0 pages
FOR W = 1 TO 4
READ WC, WR: WIDTH WC, WR
NP = 0: FOR P = 0 TO 9: E = 0: SCREEN 0, , P, 0: IF E = 0 THEN NP = P + 1
NEXT: SCREEN 0, , 0, 0
PRINT #1, "PAGES"; WC; WR; NP
NEXT
DATA 80,25, 40,25, 80,43, 80,50
WIDTH 80, 25: CLS
LOCATE 5, 5: PRINT "P0";: SCREEN 0, , 1, 0: PRINT #1, "AP1"; CSRLIN; POS(0); SCREEN(5, 5): LOCATE 7, 7: PRINT "P1";
SCREEN 0, , 0, 0: PRINT #1, "AP0"; CSRLIN; POS(0); SCREEN(5, 5); SCREEN(7, 7)
SCREEN 0, , 1, 1: PRINT #1, "AP11"; CSRLIN; POS(0); SCREEN(7, 7)
E = 0: PCOPY 1, 0: PRINT #1, "PCOPY"; E: SCREEN 0, , 0, 0: PRINT #1, "PC0"; SCREEN(7, 7); SCREEN(5, 5); CSRLIN; POS(0)
E = 0: PCOPY 0, 8: PRINT #1, "PCOPY8"; E
SCREEN 0, , 2: PRINT #1, "AP2"; CSRLIN; POS(0): CLS: PRINT #1, "AP2C"; CSRLIN; POS(0): SCREEN 0, , 0, 0
' SCREEN 0 again, and returning from graphics
COLOR 14, 1: CLS: LOCATE 5, 5: PRINT "X";: VIEW PRINT 3 TO 8: KEY ON: E = 0: SCREEN 0: PRINT #1, "S0S0"; E
DUMP "S0AGAIN"
PRINT "Y";: DUMP "S0AGAINY"
KEY OFF: VIEW PRINT: COLOR 7, 0: CLS
COLOR 14, 1: LOCATE 5, 5: PRINT "X";: SCREEN 12: PRINT #1, "G"; CSRLIN; POS(0): SCREEN 0
PRINT #1, "BACK"; CSRLIN; POS(0): PRINT "Y";: DUMP "FROMGFX"
COLOR 7, 0: WIDTH 80, 50: NR = 50: SCREEN 12: TEXTSIZE: SCREEN 0: TEXTSIZE: NR = 25: WIDTH 80, 25
SCREEN 11: WIDTH , 60: SCREEN 13: SCREEN 12: TEXTSIZE
SCREEN 11: WIDTH , 60: SCREEN 12: TEXTSIZE: SCREEN 11: TEXTSIZE: SCREEN 0: SCREEN 12: TEXTSIZE
SCREEN 9: WIDTH , 43: SCREEN 10: TEXTSIZE: SCREEN 9: TEXTSIZE
SCREEN 0: WIDTH 80, 50: WIDTH 40: TEXTSIZE: WIDTH 80, 43: WIDTH 40: TEXTSIZE: WIDTH 80, 25
' SCREEN(r, c, 1) in graphics
DATA 1,2,7,9,10,12,13
FOR MI = 1 TO 7
READ M: SCREEN M
LINE (8, 0)-(15, 7), 1, BF: LINE (16, 0)-(23, 7), 2, BF: LINE (24, 0)-(27, 7), 1, BF: LINE (28, 0)-(31, 7), 2, BF
PSET (35, 3), 2: PSET (36, 3), 1: PSET (44, 3), 1: PSET (45, 3), 2: PSET (54, 7), 3
E = 0
PRINT #1, "SA"; M; SCREEN(1, 1, 1); SCREEN(1, 2, 1); SCREEN(1, 3, 1); SCREEN(1, 4, 1); SCREEN(1, 5, 1);
PRINT #1, SCREEN(1, 6, 1); SCREEN(1, 7, 1); E
PRINT #1, "SC"; M; SCREEN(1, 1); SCREEN(1, 2); SCREEN(1, 3); SCREEN(1, 4); SCREEN(1, 5); SCREEN(1, 6); SCREEN(1, 7)
CLS: COLOR 1: PRINT "A";: COLOR 2: PRINT "A";: COLOR 3: PRINT "g";
PRINT #1, "ST"; M; SCREEN(1, 1); SCREEN(1, 1, 1); SCREEN(1, 2); SCREEN(1, 2, 1); SCREEN(1, 3); SCREEN(1, 3, 1)
NEXT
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

SUB DUMP (N$)
R0 = CSRLIN: C0 = POS(0)
PRINT #1, "S "; N$; R0; C0
FOR R = 1 TO NR
L$ = "": A$ = "": AD = 0
FOR C = 1 TO NC
CH = SCREEN(R, C): AT = SCREEN(R, C, 1)
IF CH < 32 OR CH > 126 THEN L$ = L$ + "{" + LTRIM$(STR$(CH)) + "}" ELSE L$ = L$ + CHR$(CH)
A$ = A$ + RIGHT$("0" + HEX$(AT), 2)
IF AT <> 7 THEN AD = 1
NEXT
L$ = RTRIM$(L$)
IF L$ <> "" THEN PRINT #1, "R"; R; ":"; L$
IF AD THEN PRINT #1, "A"; R; ":"; A$
NEXT
END SUB