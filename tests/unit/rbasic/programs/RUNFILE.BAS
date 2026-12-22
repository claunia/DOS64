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
' RUN file$: a file that is not there is File not found; another program runs with the files closed
ON ERROR GOTO h
OPEN "R2.BAS" FOR OUTPUT AS #1
PRINT #1, "ON ERROR GOTO h"
PRINT #1, "PRINT " + CHR$(34) + "R2" + CHR$(34) + "; a: PRINT #9, 1: PRINT " + CHR$(34) + "file" + CHR$(34) + "; e"
PRINT #1, "KILL " + CHR$(34) + "R2.BAS" + CHR$(34) + ": KILL " + CHR$(34) + "R9.TXT" + CHR$(34)
PRINT #1, "h: e = ERR: RESUME NEXT"
CLOSE #1
OPEN "R9.TXT" FOR OUTPUT AS #9
a = 3
e = 0: RUN "NOPE"
PRINT "run missing"; e
CLOSE
KILL "R9.TXT"
OPEN "R9.TXT" FOR OUTPUT AS #9
RUN "R2"
h: e = ERR: RESUME NEXT