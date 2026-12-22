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
' CALL ABSOLUTE's registers, INT 33h's mouse driver (CuteMouse) in every SCREEN mode, a string argument, and the
' timer's ticks and ports 61h and 3DAh read in a row, into C:\OUT\HW4.TXT.
DECLARE SUB LOADCODE (A$)
DEFINT A-Z
ON ERROR GOTO EH
OPEN "C:\OUT\HW4.TXT" FOR OUTPUT AS #1
DIM SHARED C$
REM registers: 8 params, last pushed is the first at [bp+6]
RESTORE C1
LOADCODE C$
DEF SEG = VARSEG(C$)
CALL ABSOLUTE(R0, R1, R2, R3, R4, R5, R6, R7, SADD(C$))
DEF SEG
PRINT #1, "DS"; HEX$(R0); " SS "; HEX$(R1); " SP "; HEX$(R2); " BP "; HEX$(R3);
PRINT #1, " CS "; HEX$(R4); " ES "; HEX$(R5); " RETIP "; HEX$(R6); " RETCS "; HEX$(R7)
PRINT #1, "VARPTR R0 "; HEX$(VARPTR(R0)); " R7 "; HEX$(VARPTR(R7));
PRINT #1, " SADD C$ "; HEX$(SADD(C$)); " VARSEG "; HEX$(VARSEG(C$))
PRINT #1, "FLAGS AX..";
RESTORE C2
LOADCODE C$
DEF SEG = VARSEG(C$)
CALL ABSOLUTE(R0, R1, R2, R3, R4, R5, R6, R7, SADD(C$))
DEF SEG
PRINT #1, " AX "; HEX$(R0); " BX "; HEX$(R1); " CX "; HEX$(R2); " DX "; HEX$(R3);
PRINT #1, " SI "; HEX$(R4); " DI "; HEX$(R5); " FL "; HEX$(R6)
REM mouse
RESTORE C3
LOADCODE C$
AX = 0
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
PRINT #1, "RESET "; HEX$(AX); " "; HEX$(BX)
AX = &H24
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
PRINT #1, "VERSION "; HEX$(AX); " "; HEX$(BX); " "; HEX$(CX)
RESTORE MODES
FOR MI = 0 TO 9
READ M
SCREEN M
AX = 3
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
PRINT #1, "MODE"; M; "START"; CX; DX;
AX = 4: CX = 5000: DX = 5000
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
AX = 3
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
PRINT #1, "MAX"; CX; DX;
AX = 4: CX = 13: DX = 13
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
AX = 3
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
PRINT #1, "13->"; CX; DX
NEXT
SCREEN 0
REM range
AX = 7: CX = 100: DX = 200
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
AX = 4: CX = 5: DX = 5
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
AX = 3
DEF SEG = VARSEG(C$): CALL ABSOLUTE(AX, BX, CX, DX, SADD(C$)): DEF SEG
PRINT #1, "RANGE 100-200 SET 5 ->"; CX; DX
REM STICK repeat
FOR I = 1 TO 3: PRINT #1, "STICK"; STICK(0); STICK(1); STICK(2); STICK(3): NEXT
REM string arg passes descriptor
RESTORE C4
LOADCODE C$
T$ = "QWERTY"
DEF SEG = VARSEG(C$): CALL ABSOLUTE(T$, R0, SADD(C$)): DEF SEG
PRINT #1, "STRARG "; HEX$(R0); " VARPTR(T$) "; HEX$(VARPTR(T$)); " SADD "; HEX$(SADD(T$))
REM CALL ABSOLUTE without DEF SEG
PRINT #1, "BDA timer"; : DEF SEG = 0: PRINT #1, PEEK(&H46C); PEEK(&H46D); PEEK(&H46E): PRINT #1, "TIMER"; TIMER
X = INP(&H61): PRINT #1, "61:"; HEX$(X);
FOR I = 1 TO 8: PRINT #1, " "; HEX$(INP(&H61)); : NEXT: PRINT #1,
FOR I = 1 TO 8: PRINT #1, " "; HEX$(INP(&H3DA)); : NEXT: PRINT #1,
CLOSE
SYSTEM
EH:
PRINT #1, " ERR"; ERR
RESUME NEXT
MODES:
DATA 0,1,2,7,8,9,10,11,12,13
C1:
DATA 85,137,229
DATA 139,94,20,140,31
DATA 139,94,18,140,23
DATA 139,94,16,137,39
DATA 139,94,14,137,47
DATA 139,94,12,140,15
DATA 139,94,10,140,7
DATA 139,70,2,139,94,8,137,7
DATA 139,70,4,139,94,6,137,7
DATA 93,202,16,0,-1
C2:
DATA 85,137,229,156
DATA 139,94,20,137,7
DATA 137,216,139,94,18,137,7
DATA 139,94,16,137,15
DATA 139,94,14,137,23
DATA 139,94,12,137,55
DATA 139,94,10,137,63
DATA 88,139,94,8,137,7
DATA 93,202,16,0,-1
C3:
DATA 85,137,229
DATA 139,94,12,139,7,80
DATA 139,94,10,139,15,81
DATA 139,94,8,139,15
DATA 139,94,6,139,23
DATA 91,88
DATA 205,51
DATA 83,139,94,12,137,7
DATA 139,94,8,137,15
DATA 139,94,6,137,23
DATA 88,139,94,10,137,7
DATA 93,202,8,0,-1
C4:
DATA 85,137,229
DATA 139,94,8,139,71,2,139,94,6,137,7
DATA 93,202,4,0,-1
SUB LOADCODE (A$)
A$ = ""
DO
READ B
IF B < 0 THEN EXIT DO
A$ = A$ + CHR$(B)
LOOP
END SUB