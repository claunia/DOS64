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
' LSET between records: the bytes the smaller holds are copied, the rest of the target stays
TYPE big
  a AS INTEGER
  b AS STRING * 3
END TYPE
TYPE small
  c AS STRING * 2
END TYPE
DIM x AS big, y AS big, s AS small
y.a = 258: y.b = "ABC"
LSET x = y
PRINT x.a; x.b
s.c = "QB"
LSET x = s
PRINT x.a; x.b
DIM l AS big
l.a = 1: l.b = "XYZ"
LSET s = l
PRINT s.c
TYPE r1
  n AS INTEGER
END TYPE
DIM q AS r1
LSET q = l
PRINT q.n