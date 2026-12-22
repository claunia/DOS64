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
' The video memory: the planes at A000h through the graphics controller's read and write modes in SCREEN 7 to 12,
' the CGA's lines at B800h in SCREEN 1 and 2, SCREEN 13's bytes and the text pages, into C:\OUT\HW3.TXT.
DECLARE SUB PLANES (L$, OF&, N%)
DEFINT A-Z
ON ERROR GOTO EH
OPEN "C:\OUT\HW3.TXT" FOR OUTPUT AS #1
RESTORE MODES
FOR MI = 0 TO 5
READ M, NC, LAST, BPL, PG&
SCREEN M, , LAST, 0
FOR X = 0 TO 15: PSET (X, 0), X MOD NC: PSET (X, 1), (15 - X) MOD NC: NEXT
PRINT #1, "MODE"; M; "PAGE"; LAST
PRINT #1, "GC AFTER PSET";
FOR I = 0 TO 8: OUT &H3CE, I: PRINT #1, " "; HEX$(INP(&H3CF)); : NEXT
OUT &H3C4, 2: PRINT #1, " MAPMASK "; HEX$(INP(&H3C5))
DEF SEG = &HA000
PLANES "P0ROW0", 0, 2
PLANES "PLROW0", PG& * LAST, 2
PLANES "PLROW1", PG& * LAST + BPL, 2
SCREEN M, , 0, 0
REM map mask write
OUT &H3CE, 5: OUT &H3CF, 0: OUT &H3CE, 8: OUT &H3CF, &HFF: OUT &H3CE, 1: OUT &H3CF, 0: OUT &H3CE, 3: OUT &H3CF, 0
OUT &H3C4, 2: OUT &H3C5, 5: POKE 2, &HF0: OUT &H3C4, 2: OUT &H3C5, 15
PRINT #1, "MAPMASK5 F0:";
FOR X = 16 TO 23: PRINT #1, POINT(X, 0); : NEXT: PRINT #1,
REM set/reset
OUT &H3CE, 0: OUT &H3CF, 3: OUT &H3CE, 1: OUT &H3CF, 15: POKE 3, &HFF
PRINT #1, "SETRESET3:";
FOR X = 24 TO 31: PRINT #1, POINT(X, 0); : NEXT: PRINT #1,
REM bit mask with latches
OUT &H3CE, 0: OUT &H3CF, 5: OUT &H3CE, 8: OUT &H3CF, &HF: Z = PEEK(3): POKE 3, 0
PRINT #1, "BITMASK0F SR5:";
FOR X = 24 TO 31: PRINT #1, POINT(X, 0); : NEXT: PRINT #1,
REM write mode 1 latch copy
OUT &H3CE, 1: OUT &H3CF, 0: OUT &H3CE, 8: OUT &H3CF, &HFF
OUT &H3CE, 5: OUT &H3CF, 1: Z = PEEK(3): POKE 5, 0
PRINT #1, "WM1 COPY:";
FOR X = 40 TO 47: PRINT #1, POINT(X, 0); : NEXT: PRINT #1,
REM write mode 2
OUT &H3CE, 5: OUT &H3CF, 2: OUT &H3CE, 8: OUT &H3CF, &HC3: Z = PEEK(6): POKE 6, 9
PRINT #1, "WM2 9 C3:";
FOR X = 48 TO 55: PRINT #1, POINT(X, 0); : NEXT: PRINT #1,
REM xor function
OUT &H3CE, 5: OUT &H3CF, 0: OUT &H3CE, 8: OUT &H3CF, &HFF: OUT &H3CE, 0: OUT &H3CF, 6: OUT &H3CE, 1: OUT &H3CF, 15
OUT &H3CE, 3: OUT &H3CF, &H18: Z = PEEK(3): POKE 3, 0
PRINT #1, "XOR 6:";
FOR X = 24 TO 31: PRINT #1, POINT(X, 0); : NEXT: PRINT #1,
REM read mode 1
OUT &H3CE, 3: OUT &H3CF, 0: OUT &H3CE, 1: OUT &H3CF, 0
OUT &H3CE, 5: OUT &H3CF, 8: OUT &H3CE, 2: OUT &H3CF, 5: OUT &H3CE, 7: OUT &H3CF, 15
PRINT #1, "READMODE1 CC5:"; HEX$(PEEK(3)); " "; HEX$(PEEK(0))
OUT &H3CE, 5: OUT &H3CF, 0
PRINT #1, "AFTER POKES PSET";
PSET (60, 0), 1
FOR I = 0 TO 8: OUT &H3CE, I: PRINT #1, " "; HEX$(INP(&H3CF)); : NEXT
PRINT #1,
DEF SEG
NEXT
REM CGA modes
SCREEN 1
FOR X = 0 TO 7: PSET (X, 0), X MOD 4: PSET (X, 1), 3 - (X MOD 4): PSET (X, 2), 1: NEXT
DEF SEG = &HB800
PRINT #1, "SCREEN1"; PEEK(0); PEEK(1); PEEK(&H2000); PEEK(&H2001); PEEK(80); PEEK(81)
POKE 82, &H1B: PRINT #1, "POKE 1B:"; POINT(4, 2); POINT(5, 2); POINT(6, 2); POINT(7, 2)
POKE &H2050, &HE4: PRINT #1, "POKE ODD E4:"; POINT(0, 3); POINT(1, 3); POINT(2, 3); POINT(3, 3)
SCREEN 2
FOR X = 0 TO 15: PSET (X, 0), X MOD 2: PSET (X, 1), 1: NEXT
PRINT #1, "SCREEN2"; PEEK(0); PEEK(1); PEEK(&H2000); PEEK(&H2001)
POKE 81, &HA5: PRINT #1, "POKE A5:";
FOR X = 8 TO 15: PRINT #1, POINT(X, 2); : NEXT: PRINT #1,
SCREEN 13
FOR X = 0 TO 15: PSET (X, 1), X + 100: NEXT
DEF SEG = &HA000
PRINT #1, "SCREEN13"; PEEK(320); PEEK(321); PEEK(335)
POKE 650, 77: PRINT #1, "POKE"; POINT(10, 2)
REM in SCREEN 13 B800 and planes
DEF SEG = &HB800: PRINT #1, "13 B800"; PEEK(0)
SCREEN 0: CLS: PRINT "AB";
DEF SEG = &HB800: PRINT #1, "TEXT"; PEEK(0); PEEK(1); PEEK(2); PEEK(3)
POKE 160, 67: POKE 161, &H1E: PRINT #1, "SCREENFN"; SCREEN(2, 1); SCREEN(2, 1, 1)
SCREEN 0, , 1, 0: CLS: PRINT "P1";
PRINT #1, "PAGE1 AT 1000"; PEEK(&H1000); " AT 800"; PEEK(&H800)
SCREEN 0, , 0, 0
DEF SEG = &HB000: PRINT #1, "B000"; PEEK(0)
DEF SEG = &HA000: PRINT #1, "A000"; PEEK(0)
DEF SEG
CLOSE
SYSTEM
EH:
PRINT #1, " ERR"; ERR
RESUME NEXT
MODES:
DATA 7,16,7,40,8192
DATA 8,16,3,80,16384
DATA 9,16,1,80,32768
DATA 10,4,1,80,32768
DATA 11,2,0,80,0
DATA 12,16,0,80,0
SUB PLANES (L$, OF&, N%)
PRINT #1, L$;
FOR P = 0 TO 3
OUT &H3CE, 4: OUT &H3CF, P
PRINT #1, " P"; LTRIM$(STR$(P)); ":";
FOR I& = OF& TO OF& + N% - 1: PRINT #1, " "; HEX$(PEEK(I&)); : NEXT
NEXT
OUT &H3CE, 4: OUT &H3CF, 0
PRINT #1,
END SUB