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
' ERDEV and ERDEV$: errors of files and ERROR leave them alone; a printer port that is not there sets them
ON ERROR GOTO h
PRINT "start"; ERDEV; "["; ERDEV$; "]"
e = 0: OPEN "NOFILE.XYZ" FOR INPUT AS #1: PRINT "missing"; e; ERDEV; LEN(ERDEV$)
e = 0: OPEN "\NODIR\X.DAT" FOR OUTPUT AS #1: PRINT "no path"; e; ERDEV; LEN(ERDEV$)
e = 0: ERROR 71: PRINT "error 71"; e; ERDEV; LEN(ERDEV$)
e = 0: ERROR 25: PRINT "error 25"; e; ERDEV; LEN(ERDEV$)
e = 0: OPEN "LPT3:" FOR OUTPUT AS #1: PRINT "lpt3"; e; ERDEV; LEN(ERDEV$)
e = 0: OPEN "NOFILE.XYZ" FOR INPUT AS #1: PRINT "missing again"; e; ERDEV; LEN(ERDEV$)
e = 0: OPEN "LPT1:" FOR OUTPUT AS #1: PRINT "lpt1"; e; ERDEV; LEN(ERDEV$)
CLOSE
END
h: e = ERR: RESUME NEXT