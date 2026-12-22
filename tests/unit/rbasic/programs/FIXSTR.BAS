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
' Fixed-length strings
DIM f AS STRING * 5
PRINT "["; f; "]"; LEN(f)
f = "ab": PRINT "["; f; "]"
f = "abcdefgh": PRINT "["; f; "]"
g$ = f: PRINT LEN(g$)
DIM h(2) AS STRING * 3
h(1) = "x": h(2) = "long"
PRINT "["; h(0); "]["; h(1); "]["; h(2); "]"
DIM k AS STRING * 4
k = f: PRINT "["; k; "]"
PRINT f = "abcde"; f = "abc"
LSET k = "z": PRINT "["; k; "]"
RSET k = "z": PRINT "["; k; "]"
MID$(f, 2, 2) = "XYZ": PRINT f