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
' SHARED, DIM SHARED, COMMON SHARED and STATIC
DIM SHARED g, arr(3)
COMMON SHARED c$
x = 5: g = 1: c$ = "common"
arr(2) = 22
CALL show
PRINT x; g
FOR i = 1 TO 3: counter: NEXT
PRINT total(1); total(2); total(3)
SUB counter
    STATIC n
    n = n + 1
    PRINT "call"; n
END SUB
SUB show
    SHARED x
    PRINT x; g; c$; arr(2)
    x = 6: g = 2
    y = 99
END SUB
FUNCTION total (v) STATIC
    t = t + v
    total = t
END FUNCTION