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
' SCREEN 0 with pages and WIDTH after PALETTE, and PALETTE USING with a bad colour in SCREEN 9 and 13: FIX4.TXT.
DEFINT A-Z
DIM P(15), L&(255)
ON ERROR GOTO EH
OPEN "C:\OUT\FIX4.TXT" FOR OUTPUT AS #1
CLS
T$ = "S0,0": PALETTE 2, 9: LOCATE 1, 1: PRINT "X"; : SCREEN 0, 0: PRINT #1, SCREEN(1, 1); : GOSUB AC
T$ = "S0,,0": PALETTE 2, 9: LOCATE 1, 1: PRINT "X"; : SCREEN 0, , 0: PRINT #1, SCREEN(1, 1); : GOSUB AC
T$ = "S0,0,0": PALETTE 2, 9: LOCATE 1, 1: PRINT "X"; : SCREEN 0, 0, 0: PRINT #1, SCREEN(1, 1); : GOSUB AC
T$ = "S0,1,1": PALETTE 2, 9: LOCATE 1, 1: PRINT "X"; : SCREEN 0, 1, 1: PRINT #1, SCREEN(1, 1); : GOSUB AC
SCREEN 0, 0, 0
T$ = "W8025same": PALETTE 2, 9: WIDTH 80, 25: GOSUB AC
T$ = "W80same": PALETTE 2, 9: WIDTH 80: GOSUB AC
PALETTE
SCREEN 9
FOR I = 0 TO 15: P(I) = 5: NEXT: P(7) = 64
T$ = "S9USING64": PALETTE USING P(0): GOSUB AC
SCREEN 13
FOR I = 0 TO 255: L&(I) = &H3F: NEXT: L&(200) = &H400000
T$ = "S13USINGBAD": PALETTE USING L&(0)
PRINT #1, T$;
FOR R = 0 TO 2
OUT &H3C7, R: PRINT #1, " "; HEX$(INP(&H3C9)); "/"; HEX$(INP(&H3C9)); "/"; HEX$(INP(&H3C9));
NEXT
PRINT #1,
SCREEN 0
CLOSE #1
PRINT "DONE4"
SYSTEM
AC:
PRINT #1, T$; ":";
FOR R = 0 TO 15
X = INP(&H3DA): OUT &H3C0, R: V = INP(&H3C1)
PRINT #1, " "; HEX$(V);
NEXT
X = INP(&H3DA): OUT &H3C0, &H20
PRINT #1,
RETURN
EH:
PRINT #1, T$; " ERR"; ERR; ERL
RESUME NEXT