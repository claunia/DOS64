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
' The errors of files under ON ERROR
ON ERROR GOTO e
PRINT "open missing"; : OPEN "NOFILE.XYZ" FOR INPUT AS #1
PRINT "bad number"; : OPEN "X.DAT" FOR OUTPUT AS #0
PRINT "twice"; : OPEN "X.DAT" FOR OUTPUT AS #1: OPEN "X.DAT" FOR OUTPUT AS #2
PRINT "used"; : OPEN "Y.DAT" FOR OUTPUT AS #1
PRINT "read output"; : INPUT #1, a$
CLOSE
PRINT "eof closed"; : PRINT EOF(3)
PRINT "past end"; : OPEN "X.DAT" FOR INPUT AS #1: INPUT #1, a$
CLOSE
PRINT "kill missing"; : KILL "NOFILE.XYZ"
PRINT "rmdir missing"; : RMDIR "NODIR"
PRINT "field over"; : OPEN "X.DAT" FOR RANDOM AS #1 LEN = 4: FIELD #1, 5 AS f$
CLOSE
KILL "X.DAT"
PRINT "end"
END
e: PRINT " err"; ERR: RESUME NEXT