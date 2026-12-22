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
' What each graphics mode sets up: its pages, the graphics cursor, and the VGA's attribute controller and
' DAC after SCREEN, PALETTE, COLOR and PALETTE USING, with the errors each statement raises.
DEFINT A-Z
DIM MD(8)
DIM SHARED PU&(255)
DATA 1,2,7,8,9,10,11,12,13
ON ERROR GOTO EH
FOR I = 0 TO 8: READ MD(I): NEXT
OPEN "C:\OUT\INFO.TXT" FOR OUTPUT AS #1
FOR MI = 0 TO 8
M = MD(MI)
SCREEN M
PRINT #1, "MODE"; M
PRINT #1, "CUR"; POINT(0); POINT(1); POINT(2); POINT(3)
NP = 0
FOR P = 0 TO 9
E = 0: SCREEN M, , P, 0
IF E = 0 THEN NP = P + 1 ELSE PRINT #1, "PERR"; E: EXIT FOR
NEXT
PRINT #1, "PAGES"; NP
E = 0: SCREEN M, , 0, NP: PRINT #1, "VPERR"; E
SCREEN M, , 0, 0
GOSUB REGS
PRINT #1, "AFTER PALETTE 1,2 3,5"
E = 0: PALETTE 1, 2: PRINT #1, "E"; E
E = 0: PALETTE 3, 5: PRINT #1, "E"; E
E = 0: PALETTE 2, 63: PRINT #1, "E"; E
E = 0: PALETTE 3, 64: PRINT #1, "E"; E
E = 0: PALETTE 4, 65536 * 10 + 256 * 20 + 30: PRINT #1, "E"; E
E = 0: PALETTE 5, -1: PRINT #1, "E"; E
E = 0: PALETTE 16, 1: PRINT #1, "E"; E
E = 0: PALETTE 6, 65536 * 64: PRINT #1, "E"; E
GOSUB REGS
PALETTE
PRINT #1, "AFTER COLOR 1,2"
E = 0: COLOR 1, 2: PRINT #1, "E"; E
E = 0: COLOR 3: PRINT #1, "E"; E
E = 0: COLOR 9, 1: PRINT #1, "E"; E
E = 0: COLOR 1, 0: PRINT #1, "E"; E
E = 0: COLOR 2, 9: PRINT #1, "E"; E
E = 0: COLOR 300: PRINT #1, "E"; E
E = 0: COLOR 15: PRINT #1, "E"; E
E = 0: COLOR 16: PRINT #1, "E"; E
E = 0: COLOR , 5: PRINT #1, "E"; E
GOSUB REGS
PSET (5, 5): PRINT #1, "PSETC"; POINT(5, 5)
PRESET (5, 5): PRINT #1, "PRESETC"; POINT(5, 5)
LINE (6, 6)-(7, 7): PRINT #1, "LINEC"; POINT(6, 6)
CIRCLE (100, 100), 10: PRINT #1, "CIRCC"; POINT(110, 100)
PRINT #1, "CUR"; POINT(0); POINT(1); POINT(2); POINT(3)
CLS: PRINT #1, "CLSCUR"; POINT(0); POINT(1); POINT(2); POINT(3)
PSET (7, 9): VIEW (10, 20)-(50, 60): PRINT #1, "VIEWCUR"; POINT(0); POINT(1); POINT(2); POINT(3)
PSET (7, 9): WINDOW (0, 0)-(10, 10): PRINT #1, "WINCUR"; POINT(0); POINT(1); POINT(2); POINT(3)
PSET (7, 9): CLS: PRINT #1, "CLSCUR"; POINT(0); POINT(1); POINT(2); POINT(3)
PSET (7, 9): SCREEN M: PRINT #1, "SCRCUR"; POINT(0); POINT(1); POINT(2); POINT(3)
PRINT #1, "PM"; PMAP(5, 0); PMAP(5, 1)
COLOR 2: PSET (3, 3): SCREEN M: PSET (4, 4): PRINT #1, "SCRCOL"; POINT(4, 4)
PALETTE 1, 0: SCREEN M: GOSUB REGS
SCREEN M, , 1, 0: PSET (1, 1), 1: SCREEN M, , 0, 0: PRINT #1, "PG0"; POINT(1, 1)
E = 0: PCOPY 0, 1: PRINT #1, "PCOPYE"; E
SCREEN M: E = 0: PCOPY 1, 0: PRINT #1, "PG"; POINT(1, 1); E
E = 0: PCOPY 0, 8: PRINT #1, "PCOPYE"; E
FOR I = 0 TO 15: PU&(I) = I: NEXT: PU&(2) = -1: PU&(3) = 7
E = 0: PALETTE USING PU&(0): PRINT #1, "PUE"; E
E = 0: PALETTE USING PU&(250): PRINT #1, "PUE"; E
GOSUB REGS
NEXT
SCREEN 0
CLOSE #1
SYSTEM
REGS:
L$ = "": D = INP(&H3DA)
FOR I = 0 TO 15: D = INP(&H3DA): OUT &H3C0, I OR &H20: L$ = L$ + STR$(INP(&H3C1)): NEXT
D = INP(&H3DA): OUT &H3C0, &H30: L$ = L$ + " M" + STR$(INP(&H3C1))
D = INP(&H3DA): OUT &H3C0, &H34: L$ = L$ + " C" + STR$(INP(&H3C1))
D = INP(&H3DA): OUT &H3C0, &H20
PRINT #1, "AC"; L$
L$ = ""
FOR I = 0 TO 255
OUT &H3C7, I: R = INP(&H3C9): G = INP(&H3C9): B = INP(&H3C9)
L$ = L$ + STR$(R * 4096& + G * 64 + B)
IF I MOD 64 = 63 THEN PRINT #1, "DAC"; L$: L$ = ""
NEXT
RETURN
EH:
E = ERR: RESUME NEXT