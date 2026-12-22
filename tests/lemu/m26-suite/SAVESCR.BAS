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
'
' Writes the text screen the previous program left, 25 rows of 80 columns without the blanks at their ends, to the
' file its command line names: the LEMU scenario's way of reading what a compiled program printed, as a compiled
' program starts with the screen DOS showed.
OPEN COMMAND$ FOR OUTPUT AS #1
FOR r = 1 TO 25
    l$ = ""
    FOR c = 1 TO 80: l$ = l$ + CHR$(SCREEN(r, c)): NEXT
    PRINT #1, RTRIM$(l$)
NEXT
CLOSE #1