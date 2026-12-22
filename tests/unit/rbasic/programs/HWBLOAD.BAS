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
' BSAVE and BLOAD: an array saved and loaded back, the file's header, and the text screen saved and loaded
DEFINT A-Z
CLS
DIM a(9)
FOR i = 0 TO 9: a(i) = i * 1000 + 1: NEXT
DEF SEG = VARSEG(a(0)): BSAVE "HWARR.BIN", VARPTR(a(0)), 20: DEF SEG
FOR i = 0 TO 9: a(i) = 0: NEXT
DEF SEG = VARSEG(a(0)): BLOAD "HWARR.BIN", VARPTR(a(0)): DEF SEG
FOR i = 0 TO 9: PRINT a(i); : NEXT: PRINT
OPEN "HWARR.BIN" FOR BINARY AS #1
h$ = INPUT$(7, #1)
PRINT "LOF"; LOF(1); "HDR"; ASC(h$); CVI(MID$(h$, 6, 2))
CLOSE #1
FOR i = 0 TO 9: a(i) = 0: NEXT
DEF SEG = VARSEG(a(0)): BLOAD "HWARR.BIN", VARPTR(a(5)): DEF SEG
FOR i = 0 TO 9: PRINT a(i); : NEXT: PRINT
LOCATE 4, 1: PRINT "SAVED ROW"
DEF SEG = &HB800: BSAVE "HWSCR.BIN", 3 * 160, 160: DEF SEG
LOCATE 4, 1: PRINT "         "
DEF SEG = &HB800: BLOAD "HWSCR.BIN", 5 * 160: DEF SEG
OPEN "HWSCR.BIN" FOR BINARY AS #1
h$ = INPUT$(7, #1)
FOR i = 1 TO 7: PRINT ASC(MID$(h$, i)); : NEXT: PRINT LOF(1)
CLOSE #1
DEF SEG = &HB800: BLOAD "HWSCR.BIN": DEF SEG
KILL "HWARR.BIN": KILL "HWSCR.BIN"
LOCATE 8, 1