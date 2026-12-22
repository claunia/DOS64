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
' IOCTL, IOCTL$ and FILEATTR on files and devices
ON ERROR GOTO h
OPEN "T.DAT" FOR OUTPUT AS #9
DIM d$(5)
d$(1) = "SCRN:": d$(2) = "KYBD:": d$(3) = "LPT1:"
d$(4) = "COM1:9600,N,8,1,CS0,DS0,CD0": d$(5) = "U.DAT"
FOR i = 1 TO 5
    e = 0
    IF i = 2 THEN OPEN d$(i) FOR INPUT AS #1 ELSE OPEN d$(i) FOR OUTPUT AS #1
    PRINT LEFT$(d$(i), 5); e; FILEATTR(1, 1); FILEATTR(1, 2);
    e = 0: IOCTL #1, "X": PRINT e;
    e = 0: s$ = "?": s$ = IOCTL$(1): PRINT e; s$
    CLOSE #1
NEXT
OPEN "U.DAT" FOR RANDOM AS #1: PRINT "random"; FILEATTR(1, 1): CLOSE #1
OPEN "U.DAT" FOR APPEND AS #1: PRINT "append"; FILEATTR(1, 1): CLOSE #1
OPEN "U.DAT" FOR BINARY AS #1: PRINT "binary"; FILEATTR(1, 1): CLOSE #1
OPEN "U.DAT" FOR INPUT AS #1: PRINT "input"; FILEATTR(1, 1): CLOSE #1
e = 0: f = FILEATTR(1, 1): PRINT "closed"; e
e = 0: f = FILEATTR(9, 0): PRINT "attribute 0"; e
e = 0: f = FILEATTR(9, 3): PRINT "attribute 3"; e
e = 0: f = FILEATTR(0, 1): PRINT "number 0"; e
e = 0: IOCTL #5, "X": PRINT "ioctl closed"; e
e = 0: s$ = IOCTL$(5): PRINT "ioctl$ closed"; e
e = 0: IOCTL #9, "": PRINT "ioctl empty"; e
OPEN "U.DAT" FOR OUTPUT AS #2: OPEN "V.DAT" FOR OUTPUT AS #3
PRINT "handles"; FILEATTR(9, 2); FILEATTR(2, 2); FILEATTR(3, 2)
CLOSE #2: OPEN "W.DAT" FOR OUTPUT AS #4
PRINT "reused"; FILEATTR(4, 2)
CLOSE
KILL "T.DAT": KILL "U.DAT": KILL "V.DAT": KILL "W.DAT"
END
h: e = ERR: RESUME NEXT