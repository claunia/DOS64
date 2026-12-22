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
' The BIOS's data area (PEEK at 0040:0000) and the VGA's registers and DAC (INP) in every SCREEN mode, after
' WIDTH, pages and PALETTE, into C:\OUT\HW1.TXT.
DECLARE SUB DUMP (L$, SG&, OF&, N%)
DECLARE SUB PORTS ()
DEFINT A-Z
DIM SHARED MD(13)
ON ERROR GOTO EH
OPEN "C:\OUT\HW1.TXT" FOR OUTPUT AS #1
DATA 0,1,2,7,8,9,10,11,12,13
FOR MI = 0 TO 9: READ MD(MI): NEXT
FOR MI = 0 TO 9
M = MD(MI)
SCREEN M
LOCATE 3, 5: PRINT "X";
PRINT #1, "MODE"; M
DUMP "BDA", &H40, 0, 256
PORTS
NEXT
SCREEN 0: WIDTH 40: LOCATE 2, 3: PRINT "Y";
PRINT #1, "MODE 0 W40"
DUMP "BDA", &H40, 0, 256
PORTS
WIDTH 80, 43: LOCATE 4, 6: PRINT "Y";
PRINT #1, "MODE 0 W80x43"
DUMP "BDA", &H40, 0, 256
PORTS
WIDTH 80, 50
PRINT #1, "MODE 0 W80x50"
DUMP "BDA", &H40, 0, 256
WIDTH 80, 25
SCREEN 0, , 2, 1: LOCATE 5, 7: PRINT "Z";
PRINT #1, "MODE 0 PAGES 2 1"
DUMP "BDA", &H40, 0, 256
SCREEN 0, , 0, 0
LOCATE , , 1, 2, 5
PRINT #1, "LOCATE CURSOR 1,2,5"
DUMP "BDA", &H40, &H60, 4
SCREEN 7, , 3, 2
PRINT #1, "MODE 7 PAGES 3 2"
DUMP "BDA", &H40, 0, 256
SCREEN 12: PALETTE 6, 63: PALETTE 1, &H3F0000
PRINT #1, "MODE 12 PALETTE 6,63 1,&H3F0000"
PORTS
SCREEN 7: PALETTE 1, 4: PALETTE 9, 60
PRINT #1, "MODE 7 PALETTE 1,4 9,60"
PORTS
SCREEN 13: PALETTE 20, &H3F0000
PRINT #1, "MODE 13 PALETTE 20"
PORTS
SCREEN 1: COLOR 1, 0
PRINT #1, "MODE 1 COLOR 1,0"
PORTS
SCREEN 0
CLOSE
SYSTEM
EH:
PRINT #1, "ERR"; ERR
RESUME NEXT
PL:
DATA &H20,&H21,&H40,&H41,&H42,&H60,&H61,&H64,&H201,&H300,&H378,&H379,&H3BA,&H3C0
DATA &H3C2,&H3C3,&H3C4,&H3C6,&H3C7,&H3C8,&H3CA,&H3CC,&H3CE,&H3D4,&H3DA,&H3D8,&H3D9,0

SUB DUMP (L$, SG&, OF&, N%)
DEF SEG = SG&
PRINT #1, L$;
FOR I& = OF& TO OF& + N% - 1
IF (I& - OF&) MOD 16 = 0 THEN PRINT #1, : PRINT #1, RIGHT$("000" + HEX$(I&), 4); ":";
PRINT #1, " "; RIGHT$("0" + HEX$(PEEK(I&)), 2);
NEXT
PRINT #1,
DEF SEG
END SUB

SUB PORTS
PRINT #1, "PORTS";
RESTORE PL
DO
READ P
IF P = 0 THEN EXIT DO
PRINT #1, " "; HEX$(P); "="; HEX$(INP(P));
LOOP
PRINT #1,
PRINT #1, "SEQ";
FOR I = 0 TO 4: OUT &H3C4, I: PRINT #1, " "; HEX$(INP(&H3C5)); : NEXT
PRINT #1,
PRINT #1, "GC";
FOR I = 0 TO 8: OUT &H3CE, I: PRINT #1, " "; HEX$(INP(&H3CF)); : NEXT
PRINT #1,
PRINT #1, "CRTC";
FOR I = 0 TO &H18: OUT &H3D4, I: PRINT #1, " "; HEX$(INP(&H3D5)); : NEXT
PRINT #1,
PRINT #1, "AC";
FOR I = 0 TO &H14: X = INP(&H3DA): OUT &H3C0, I OR &H20: PRINT #1, " "; HEX$(INP(&H3C1)); : NEXT
X = INP(&H3DA)
PRINT #1,
PRINT #1, "DAC";
FOR I = 0 TO 255
OUT &H3C7, I
R = INP(&H3C9): G = INP(&H3C9): B = INP(&H3C9)
IF I MOD 8 = 0 THEN PRINT #1, : PRINT #1, HEX$(I); ":";
PRINT #1, " "; HEX$(R); ","; HEX$(G); ","; HEX$(B);
NEXT
PRINT #1,
END SUB