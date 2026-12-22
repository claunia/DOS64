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
' RUN line: the files closed and the variables cleared, then the program from that line
10 OPEN "R.TXT" FOR APPEND AS #9
PRINT #9, "x";
PRINT "start"; a; "["; b$; "]"; LOF(9)
IF a = 0 THEN a = 5: b$ = "x": RUN 20
PRINT "not here"
20 ON ERROR GOTO h
e = 0: PRINT #9, "y": PRINT "file"; e; a; "["; b$; "]"
n = n + 1: IF n < 3 THEN GOSUB 30
KILL "R.TXT"
END
30 PRINT "gosub"; n: RETURN
h: e = ERR: RESUME NEXT