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
' CHAIN: the files stay open, and the variables COMMON names in the same places keep their values
COMMON score, n$, arr()
DIM arr(5)
OPEN "P2.BAS" FOR OUTPUT AS #1
PRINT #1, "COMMON score, n$, arr()"
PRINT #1, "PRINT #9, " + CHR$(34) + "P2" + CHR$(34) + "; score; n$; other; arr(2); UBOUND(arr)"
PRINT #1, "CLOSE"
PRINT #1, "OPEN " + CHR$(34) + "R9.TXT" + CHR$(34) + " FOR INPUT AS #1"
PRINT #1, "LINE INPUT #1, a$: PRINT a$: LINE INPUT #1, a$: PRINT a$"
PRINT #1, "CLOSE: KILL " + CHR$(34) + "R9.TXT" + CHR$(34) + ": KILL " + CHR$(34) + "P2.BAS" + CHR$(34)
CLOSE #1
OPEN "R9.TXT" FOR OUTPUT AS #9
score = 42: n$ = "nm": other = 9: arr(2) = 7
ON ERROR GOTO h
CHAIN "NOPE": PRINT #9, "chain missing"; e
CHAIN "P2"
h: e = ERR: RESUME NEXT