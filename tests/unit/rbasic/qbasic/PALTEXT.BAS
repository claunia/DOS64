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
' PALETTE and PALETTE USING in SCREEN 0, read back from the attribute controller and the DAC, into C:\OUT\FIX2.TXT.
DEFINT A-Z
DIM P(15), Q(10), PL&(15)
ON ERROR GOTO EH
OPEN "C:\OUT\FIX2.TXT" FOR OUTPUT AS #1
SCREEN 0: WIDTH 80, 25
T$ = "DEF": GOSUB AC
T$ = "P1,4": PALETTE 1, 4: GOSUB AC
T$ = "P1,63": PALETTE 1, 63: GOSUB AC
T$ = "P1,64": PALETTE 1, 64: GOSUB AC
T$ = "P15,0": PALETTE 15, 0: GOSUB AC
T$ = "P16,0": PALETTE 16, 0: GOSUB AC
T$ = "P-1,0": PALETTE -1, 0: GOSUB AC
T$ = "P0,-1": PALETTE 0, -1: GOSUB AC
T$ = "P1,-2": PALETTE 1, -2: GOSUB AC
T$ = "P2,255": PALETTE 2, 255: GOSUB AC
T$ = "P2,&H3F3F3F": PALETTE 2, &H3F3F3F: GOSUB AC
T$ = "P0,1": PALETTE 0, 1: GOSUB AC
T$ = "P": PALETTE: GOSUB AC
FOR I = 0 TO 15: P(I) = (I * 3 + 1) MOD 64: PL&(I) = (I * 5 + 2) MOD 64: NEXT
P(3) = -1
T$ = "USING": PALETTE USING P(0): GOSUB AC
T$ = "USINGL": PALETTE USING PL&(0): GOSUB AC
T$ = "USINGQ": PALETTE: PALETTE USING Q(0): GOSUB AC
T$ = "USING5": PALETTE: PALETTE USING P(5): GOSUB AC
P(7) = 64
T$ = "USING64": PALETTE: PALETTE USING P(0): GOSUB AC
PALETTE
T$ = "SCR0": PALETTE 2, 9: SCREEN 0: GOSUB AC
T$ = "SCR00": PALETTE 2, 9: SCREEN 0, 0, 0: GOSUB AC
PALETTE
T$ = "W40": PALETTE 2, 9: WIDTH 40: GOSUB AC
T$ = "W80": WIDTH 80: GOSUB AC
PALETTE
T$ = "W8050": PALETTE 2, 9: WIDTH 80, 50: GOSUB AC
T$ = "W8025": WIDTH 80, 25: GOSUB AC
PALETTE
T$ = "S12S0": PALETTE 2, 9: SCREEN 12: SCREEN 0: GOSUB AC
T$ = "COL": PALETTE 2, 9: COLOR 1, 2, 5: GOSUB AC
T$ = "CLS": CLS: GOSUB AC
COLOR 7, 0, 0
PALETTE
CLOSE #1
PRINT "DONE2"
SYSTEM
AC:
PRINT #1, T$; ":";
FOR R = 0 TO 20
X = INP(&H3DA): OUT &H3C0, R: V = INP(&H3C1)
PRINT #1, " "; HEX$(V);
NEXT
X = INP(&H3DA): OUT &H3C0, &H20
PRINT #1, " D";
FOR R = 0 TO 63 STEP 9
OUT &H3C7, R: PRINT #1, " "; HEX$(INP(&H3C9)); "/"; HEX$(INP(&H3C9)); "/"; HEX$(INP(&H3C9));
NEXT
PRINT #1,
RETURN
EH:
PRINT #1, T$; " ERR"; ERR; ERL
RESUME NEXT