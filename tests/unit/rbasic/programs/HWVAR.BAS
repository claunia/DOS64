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
' VARPTR, VARSEG and SADD with PEEK and POKE: variables, strings, arrays and records in QBasic's layout
DEFINT A-Z
TYPE rec
  x AS INTEGER
  n AS STRING * 3
  d AS DOUBLE
END TYPE
DIM r AS rec
DIM ar(10), sa$(3)
a = &H1234: DEF SEG = VARSEG(a): POKE VARPTR(a), &H21: DEF SEG
PRINT "A "; HEX$(a); PEEK(VARPTR(a) + 1)
l& = 0: DEF SEG = VARSEG(l&): POKE VARPTR(l&) + 3, &H40: PRINT "L "; HEX$(l&): DEF SEG
d# = 1: s! = 1.5: DEF SEG = VARSEG(d#): PRINT "D"; PEEK(VARPTR(d#) + 7); PEEK(VARPTR(d#) + 6)
PRINT "S"; PEEK(VARPTR(s!) + 3); PEEK(VARPTR(s!) + 2): DEF SEG
t$ = "HELLO"
DEF SEG = VARSEG(t$): POKE SADD(t$), 74: PRINT t$; PEEK(VARPTR(t$)); PEEK(SADD(t$) + 4)
POKE VARPTR(t$), 3: PRINT t$; LEN(t$)
PRINT "SADD"; (PEEK(VARPTR(t$) + 2) + 256& * PEEK(VARPTR(t$) + 3)) = (SADD(t$) AND &HFFFF&)
u$ = "": PRINT "EMPTY"; SADD(u$); PEEK(VARPTR(u$)): DEF SEG
ar(3) = 258
DEF SEG = VARSEG(ar(0)): PRINT "AR"; PEEK(VARPTR(ar(3))); PEEK(VARPTR(ar(0)) + 7)
POKE VARPTR(ar(5)), 7: PRINT ar(5); VARPTR(ar(1)) - VARPTR(ar(0)): DEF SEG
PRINT "FAR"; VARSEG(ar(0)) <> VARSEG(a); VARSEG(a) = VARSEG(t$); VARSEG(sa$(0)) = VARSEG(a)
sa$(1) = "XY": PRINT "SA"; VARPTR(sa$(1)) - VARPTR(sa$(0))
DEF SEG = VARSEG(sa$(1)): PRINT PEEK(VARPTR(sa$(1))); PEEK(SADD(sa$(1)) + 1): DEF SEG
r.x = 513: r.n = "QB": r.d = -2
DEF SEG = VARSEG(r): PRINT "REC"; PEEK(VARPTR(r)); PEEK(VARPTR(r.n)); VARPTR(r.d) - VARPTR(r)
POKE VARPTR(r.n) + 2, 33: PRINT r.n; PEEK(VARPTR(r.d) + 7): DEF SEG
p$ = VARPTR$(a): PRINT "VP$"; LEN(p$); ASC(p$); CVI(MID$(p$, 2)) = VARPTR(a)