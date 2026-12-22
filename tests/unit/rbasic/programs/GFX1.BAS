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
' Graphics statements checked through POINT, GET and PUT's array, PMAP, VIEW, PALETTE USING
ON ERROR GOTO e
SCREEN 13
PSET (10, 10), 4
LINE (0, 20)-(50, 20), 2
LINE (60, 0)-(80, 15), 3, BF
CIRCLE (160, 100), 20, 5
PAINT (160, 100), 6, 5
a$ = STR$(POINT(10, 10)) + STR$(POINT(25, 20)) + STR$(POINT(70, 5)) + STR$(POINT(160, 100)) + STR$(POINT(140, 100))
DIM img%(100)
GET (60, 0)-(63, 3), img%
h$ = STR$(img%(0)) + STR$(img%(1)) + STR$(img%(2))
PUT (100, 100), img%, PSET
b$ = STR$(POINT(100, 100)) + STR$(POINT(103, 103)) + STR$(POINT(104, 104))
PUT (100, 100), img%, XOR
b$ = b$ + STR$(POINT(100, 100))
WINDOW (0, 0)-(319, 199)
c$ = STR$(PMAP(10, 0)) + STR$(PMAP(10, 1))
WINDOW
VIEW (10, 10)-(50, 50), 1, 2
d$ = STR$(POINT(10, 10)) + STR$(POINT(0, 0)) + STR$(POINT(45, 45))
VIEW
DIM pal&(255)
FOR i = 0 TO 255: pal&(i) = i MOD 64: NEXT
PALETTE USING pal&(0)
PALETTE USING pal&(250)
PALETTE
LINE -(5, 5), 7
d$ = d$ + STR$(POINT(0)) + STR$(POINT(1))
SCREEN 0
WIDTH 80
PRINT a$
PRINT h$
PRINT b$
PRINT c$
PRINT d$
PRINT e$
END
e: e$ = e$ + STR$(ERR): RESUME NEXT