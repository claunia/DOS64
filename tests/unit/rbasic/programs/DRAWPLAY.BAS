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
' DRAW and PLAY with VARPTR$, checked through POINT and PLAY(n)
SCREEN 1
DRAW "C2 BM10,10 R5"
a = 20: b = 3
DRAW "BM=" + VARPTR$(a) + ",30 C3 R=" + VARPTR$(b)
m$ = "BM50,50 C1 D4"
DRAW "X" + VARPTR$(m$)
r$ = STR$(POINT(15, 10)) + STR$(POINT(16, 10)) + STR$(POINT(23, 30))
r$ = r$ + STR$(POINT(24, 30)) + STR$(POINT(50, 54)) + STR$(POINT(50, 55))
r$ = r$ + STR$(POINT(0)) + STR$(POINT(1))
SCREEN 0
WIDTH 80
PRINT r$
n$ = "CDE"
PLAY "MB T255 L64 X" + VARPTR$(n$)
PRINT PLAY(0)
o = 2
PLAY "O=" + VARPTR$(o) + " L64 C"
PRINT PLAY(0)
DO: LOOP UNTIL PLAY(0) = 0
PRINT "done"
END