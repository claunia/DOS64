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
' TIMER's steps, midnight, and the forms TIME$ and DATE$ take.
DEFINT A-Z
COMMON SHARED E
ON ERROR GOTO EH
OPEN "C:\OUT\SCREEN6.TXT" FOR OUTPUT AS #1
PRINT #1, "NOW "; DATE$; " "; TIME$
TIME$ = "00:00:05"
T! = TIMER: N = 0
DO
U! = TIMER
IF U! <> T! THEN PRINT #1, "T"; U!; U! * 1000; TIME$: T! = U!: N = N + 1
LOOP UNTIL N > 40
TIME$ = "23:59:58": T! = TIMER: PRINT #1, "LATE"; T!
DO: U! = TIMER: LOOP UNTIL U! < T!
PRINT #1, "WRAP"; T!; U!; TIME$; " "; DATE$
DATA "1","1:2","01:02:03","13:5:7","24:00:00","23:59:60","23:60:00","1:2:3:4","","  1:2","1.2.3","12:","aa","-1"
DATA "1:2:3 ","1:2:","001:2:3","1:02:003","12:3:4.5","9","25","0:0:0","1: 2","+1:2:3"
FOR I = 1 TO 24
READ S$: E = 0: TIME$ = "10:20:30": TIME$ = S$: PRINT #1, "TS["; S$; "]"; E; TIME$
NEXT
DATA "1-2-1990","01/02/1990","1-2-90","12-31-2099","1-1-1979","1-1-1980","1-1-2100","13-1-1990","2-30-1990"
DATA "2-29-1991","2-29-1992","1-2","1990-1-2","01-02-1990x","1/2-90","1-2-0","1-2-79","1-2-80","1-2-99","1-2-100"
DATA "1-2-1","0-1-1990","1-0-1990"," 1-2-1990","1-2-1990 ","1-2-19900","001-2-1990","1.2.1990","1-2-01990"
FOR I = 1 TO 29
READ S$: E = 0: DATE$ = "06-15-1995": DATE$ = S$: PRINT #1, "DS["; S$; "]"; E; DATE$
NEXT
CLOSE #1
SYSTEM
EH:
E = ERR: RESUME NEXT