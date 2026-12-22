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
' The loops of RBASIC's speed measure (docs/TESTING.md): each prints its seconds.
DECLARE SUB inc (x AS LONG)
DEFINT A-Z
n& = 200000
t! = TIMER
FOR i& = 1 TO n&
k = k + 1
IF k > 1000 THEN k = 0
NEXT
PRINT "LOOP4"; TIMER - t!
t! = TIMER
FOR i& = 1 TO n&
k = (k + 7) AND 255
NEXT
PRINT "INT"; TIMER - t!
t! = TIMER
FOR i& = 1 TO n&
x# = x# + i& * 1.5
NEXT
PRINT "FLT"; TIMER - t!
t! = TIMER
FOR i& = 1 TO n&
a$ = a$ + "x"
IF LEN(a$) > 100 THEN a$ = ""
NEXT
PRINT "STR"; TIMER - t!
DIM a(1000)
t! = TIMER
FOR i& = 1 TO n&
j = i& AND 511
a(j + 1) = a(j) + 1
NEXT
PRINT "ARR"; TIMER - t!
DIM c AS LONG
t! = TIMER
FOR i& = 1 TO n&
inc c
NEXT
PRINT "SUB"; TIMER - t!
SUB inc (x AS LONG)
x = x + 1
END SUB