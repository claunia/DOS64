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
' PEEK and POKE of the BIOS's data and of the video memory, in SCREEN 0 and 13
DEFINT A-Z
CLS
LOCATE 5, 10: PRINT "AB";
DEF SEG = &H40
r1$ = "BDA" + STR$(PEEK(&H49)) + STR$(PEEK(&H4A)) + STR$(PEEK(&H4C) + 256 * PEEK(&H4D))
r1$ = r1$ + STR$(PEEK(&H50)) + STR$(PEEK(&H51)) + STR$(PEEK(&H62)) + STR$(PEEK(&H84)) + STR$(PEEK(&H85))
DEF SEG = &HB800
POKE 0, 65: POKE 1, &H1E: POKE 2, 66
r2$ = "B800" + STR$(PEEK(4 * 160 + 18)) + STR$(PEEK(4 * 160 + 19)) + STR$(SCREEN(1, 1)) + STR$(SCREEN(1, 1, 1))
r2$ = r2$ + STR$(SCREEN(1, 2))
DEF SEG = 0
r3$ = "LOW" + STR$(PEEK(&H449)) + STR$(PEEK(&H44A))
SCREEN 13
PSET (10, 0), 5: PSET (5, 1), 77
DEF SEG = &HA000
r4$ = "A000" + STR$(PEEK(10)) + STR$(PEEK(325)) + STR$(PEEK(11))
POKE 20, 9: POKE 321, 200
r4$ = r4$ + STR$(POINT(20, 0)) + STR$(POINT(1, 1))
DEF SEG = &H40
r4$ = r4$ + " BDA" + STR$(PEEK(&H49)) + STR$(PEEK(&H4A))
DEF SEG
SCREEN 0
WIDTH 80
PRINT r1$: PRINT r2$: PRINT r3$: PRINT r4$
DEF SEG = &H40: f = PEEK(&H17): POKE &H17, f OR &H40: g = PEEK(&H17): POKE &H17, f: DEF SEG
PRINT "CAPS"; (g AND &H40) \ &H40