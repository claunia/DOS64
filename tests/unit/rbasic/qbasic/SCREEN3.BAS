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
' Text in each graphics mode: its rows and columns, a character's cell over a filled screen, SCREEN(row, col),
' scrolling, the CLS forms with VIEW and VIEW PRINT, and what WIDTH does in the mode.
DEFINT A-Z
DECLARE SUB CELL (R, C, CH)
DECLARE SUB STRIP (X0, W)
DECLARE SUB GRID ()
DECLARE SUB TEXTSIZE ()
COMMON SHARED E, M, GW, GH, CH
ON ERROR GOTO EH
OPEN "C:\OUT\SCREEN3.TXT" FOR OUTPUT AS #1
DIM MD(8), MW(8), MH(8), MC(8)
DATA 1,320,200,8, 2,640,200,8, 7,320,200,8, 8,640,200,8, 9,640,350,14, 10,640,350,14, 11,640,480,16, 12,640,480,16, 13
DATA 320,200,8
FOR I = 0 TO 8: READ MD(I), MW(I), MH(I), MC(I): NEXT
FOR MI = 0 TO 8
M = MD(MI): GW = MW(MI): GH = MH(MI): CH = MC(MI)
SCREEN M: PRINT #1, "MODE"; M
TEXTSIZE
' initial cursor and scroll region
PRINT #1, "CUR"; CSRLIN; POS(0)
FOR I = 1 TO 70: PRINT "L"; I: NEXT: PRINT #1, "AFTER70"; CSRLIN; POS(0)
CLS: PRINT #1, "CLSCUR"; CSRLIN; POS(0)
' glyph over a filled screen
FC = 2: IF M = 2 OR M = 11 THEN FC = 1
LINE (0, 0)-(GW - 1, GH - 1), FC, BF
TC = 3: IF M = 2 OR M = 11 THEN TC = 1
IF M <> 1 AND M <> 2 AND M <> 11 THEN E = 0: COLOR TC: PRINT #1, "COLOR"; E
LOCATE 2, 3: PRINT "A";: PRINT #1, "PA"; CSRLIN; POS(0)
CELL 2, 3, CH
E = 0: PRINT #1, "SCRF"; SCREEN(2, 3); SCREEN(2, 3, 1); SCREEN(2, 4); SCREEN(1, 1); E
LOCATE 3, 3: PRINT CHR$(219); CHR$(0); " ";
CELL 3, 3, CH: CELL 3, 4, CH: CELL 3, 5, CH
E = 0: PRINT #1, "SCRF2"; SCREEN(3, 3); SCREEN(3, 4); SCREEN(3, 5); E
' scrolling: what moves and what the new line holds
LOCATE 1, 1: PRINT "Z";: PSET (2, 0), FC
LOCATE 25, 1: PRINT "Y": PRINT: PRINT #1, "PSCROLL"; CSRLIN; POS(0)
STRIP 0, 16
' CLS forms
LINE (0, 0)-(GW - 1, GH - 1), FC, BF: CLS 2: PRINT #1, "CLS2"; CSRLIN; POS(0): GRID
LINE (0, 0)-(GW - 1, GH - 1), FC, BF: LOCATE 5, 5: CLS 1: PRINT #1, "CLS1"; CSRLIN; POS(0): GRID
LINE (0, 0)-(GW - 1, GH - 1), FC, BF: VIEW (16, 16)-(GW / 2, GH / 2): LOCATE 5, 5: CLS
PRINT #1, "CLSV"; CSRLIN; POS(0); POINT(0); POINT(1): GRID
VIEW: LINE (0, 0)-(GW - 1, GH - 1), FC, BF: VIEW (16, 16)-(GW / 2, GH / 2): VIEW PRINT 5 TO 10: CLS 2
PRINT #1, "CLSVP2"; CSRLIN; POS(0): GRID
VIEW: VIEW PRINT: LINE (0, 0)-(GW - 1, GH - 1), FC, BF: VIEW PRINT 5 TO 10: CLS: PRINT #1, "CLSVP"; CSRLIN; POS(0): GRID
VIEW: VIEW PRINT: LINE (0, 0)-(GW - 1, GH - 1), FC, BF: VIEW PRINT 5 TO 10: CLS 0: PRINT #1, "CLSVP0"; CSRLIN; POS(0)
GRID
VIEW: VIEW PRINT: LINE (0, 0)-(GW - 1, GH - 1), FC, BF: VIEW PRINT 5 TO 10: LOCATE 10, 1: PRINT "X": PRINT "Y";
PRINT #1, "VPSCR"; CSRLIN; POS(0): GRID
VIEW PRINT
' key line
CLS: KEY 1, "ab": KEY ON: PRINT #1, "KEYON": TEXTSIZE: KEY OFF: CLS
' colour of text after COLOR fg, bg
IF M >= 7 AND M <= 10 THEN E = 0: COLOR TC, 1: PRINT #1, "CBG"; E: LOCATE 4, 1: PRINT "A";: CELL 4, 1, CH
' WIDTH in this mode
FOR W = 1 TO 8
SCREEN 0: SCREEN M: READ WC, WR
E = 0
IF WC = 0 THEN WIDTH , WR ELSE IF WR = 0 THEN WIDTH WC ELSE WIDTH WC, WR
DEF SEG = 0: BM = PEEK(&H449): DEF SEG
PRINT #1, "WIDTH"; WC; WR; E; BM: TEXTSIZE
NEXT
RESTORE WD
NEXT
CLOSE #1
SYSTEM
WD:
DATA 40,0, 80,0, 0,25, 0,30, 0,43, 0,50, 0,60, 80,60
EH:
E = ERR: RESUME NEXT

SUB CELL (R, C, CH)
PRINT #1, "CELL"; R; C
X0 = (C - 1) * 8: Y0 = (R - 1) * CH
FOR Y = Y0 TO Y0 + CH - 1
L$ = ""
FOR X = X0 TO X0 + 7: L$ = L$ + HEX$(POINT(X, Y)): NEXT
PRINT #1, L$
NEXT
END SUB

SUB GRID
FOR Y = 4 TO GH - 1 STEP 8
L$ = ""
FOR X = 4 TO GW - 1 STEP 8: L$ = L$ + HEX$(POINT(X, Y)): NEXT
PRINT #1, L$
NEXT
END SUB

SUB STRIP (X0, W)
FOR Y = 0 TO GH - 1
L$ = ""
FOR X = X0 TO X0 + W - 1: L$ = L$ + HEX$(POINT(X, Y)): NEXT
PRINT #1, Y; L$
NEXT
END SUB

SUB TEXTSIZE
R = 0: C = 0
FOR I = 1 TO 61: E = 0: LOCATE I, 1: IF E = 0 THEN R = I
NEXT
FOR I = 1 TO 81: E = 0: LOCATE 1, I: IF E = 0 THEN C = I
NEXT
NP = 0
FOR P = 0 TO 8: E = 0: SCREEN , , P, 0: IF E = 0 THEN NP = P + 1
NEXT
SCREEN , , 0, 0
PRINT #1, "TEXT"; R; C; NP
END SUB