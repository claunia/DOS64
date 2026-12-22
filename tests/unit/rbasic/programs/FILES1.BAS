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
' Sequential files: PRINT #, WRITE #, PRINT # USING, LINE INPUT #, INPUT #, EOF, LOF, LOC, SEEK, APPEND
OPEN "T1.DAT" FOR OUTPUT AS #1
PRINT #1, "hello"; 12; -3.5
PRINT #1, "a", "b"; TAB(20); "c"
WRITE #1, "quoted, text", 42, 1.5
PRINT #1, USING "##.## \  \"; 3.14159; "abcdef"
CLOSE #1
OPEN "T1.DAT" FOR INPUT AS #2
LINE INPUT #2, l$: PRINT "["; l$; "]"
LINE INPUT #2, l$: PRINT "["; l$; "]"
INPUT #2, a$, n%, x!
PRINT a$; n%; x!
LINE INPUT #2, l$: PRINT "["; l$; "]"
PRINT EOF(2); LOF(2); LOC(2); SEEK(2)
CLOSE
OPEN "T1.DAT" FOR APPEND AS #1
PRINT #1, "more"
PRINT LOF(1); FREEFILE
CLOSE #1
OPEN "T1.DAT" FOR INPUT AS #1
DO UNTIL EOF(1): LINE INPUT #1, l$: c = c + 1: LOOP
PRINT "lines"; c; l$
CLOSE #1
KILL "T1.DAT"
END