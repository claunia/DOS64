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
' DEF FN in one line and in a block, its parameters and the module's variables
DEF fnsq (x) = x * x
DEF fnadd# (a#, b#) = a# + b#
DEF fnhello$ (n$) = "hello " + n$
DEF fnk = k * 2
x = 3
PRINT fnsq(4); x; fnadd#(1, 2); fnhello$("world")
k = 21: PRINT fnk
DEF fnmax (a, b)
    IF a > b THEN fnmax = a: EXIT DEF
    fnmax = b
    g = g + 1
END DEF
PRINT fnmax(3, 9); fnmax(9, 3); g
DEF fnloc (v)
    STATIC t
    t = t + v: z = z + 1
    fnloc = t
END DEF
PRINT fnloc(1); fnloc(2); t; z
PRINT fnsq(2) + fnsq(3)