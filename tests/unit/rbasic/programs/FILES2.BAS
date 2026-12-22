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
' RANDOM files with FIELD, LSET and RSET, BINARY files with GET and PUT, NAME, MKDIR, CHDIR, RMDIR
TYPE rec
  n AS INTEGER
  s AS STRING * 6
END TYPE
DIM r AS rec
OPEN "T2.DAT" FOR RANDOM AS #1 LEN = 16
FIELD #1, 4 AS a$, 12 AS b$
LSET a$ = "abcd": RSET b$ = "right"
PUT #1, 1
LSET a$ = MKI$(513): LSET b$ = "x"
PUT #1
PRINT LOC(1); LOF(1)
GET #1, 1
PRINT "["; a$; "]["; b$; "]"
GET #1, 2
PRINT CVI(a$); "["; RTRIM$(b$); "]"
CLOSE #1
PRINT "after close["; a$; "]"; LEN(b$)
OPEN "T2.DAT" FOR BINARY AS #1
GET #1, 1, n%
PRINT n%, HEX$(n%)
r.n = -2: r.s = "binary"
PUT #1, 40, r
SEEK #1, 40
GET #1, , r2%
PRINT r2%; SEEK(1); LOF(1)
s$ = SPACE$(3)
GET #1, 42, s$
PRINT s$
CLOSE #1
NAME "T2.DAT" AS "T3.DAT"
OPEN "T3.DAT" FOR INPUT AS #1: PRINT LOF(1): CLOSE #1
KILL "T3.DAT"
MKDIR "TDIR"
CHDIR "TDIR"
OPEN "IN.TXT" FOR OUTPUT AS #1: CLOSE #1
CHDIR ".."
KILL "TDIR\IN.TXT"
RMDIR "TDIR"
PRINT "done"
END