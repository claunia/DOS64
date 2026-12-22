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
' User types: TYPE ... END TYPE, nesting, fixed strings, arrays of records
TYPE pt
    x AS INTEGER
    y AS INTEGER
END TYPE
TYPE shape
    nm AS STRING * 8
    origin AS pt
    size AS SINGLE
    id AS LONG
    weight AS DOUBLE
END TYPE
DIM p AS pt, s AS shape
p.x = 3: p.y = 4
PRINT p.x; p.y; LEN(p); LEN(s)
s.nm = "square": s.origin = p: s.size = 2.5: s.id = 70000
PRINT "["; s.nm; "]"; s.origin.x; s.origin.y; s.size; s.id
DIM ps(3) AS pt
FOR i = 0 TO 3: ps(i).x = i: ps(i).y = i * 2: NEXT
PRINT ps(2).x; ps(2).y; ps(3).y
DIM t AS pt
t = ps(3): PRINT t.x; t.y
s.weight = 1 / 3: PRINT s.weight
SWAP p, t: PRINT p.x; t.x