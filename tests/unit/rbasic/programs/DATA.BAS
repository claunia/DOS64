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
' DATA, READ and RESTORE
READ a, b$, c#
PRINT a; b$; c#
READ d, e$: PRINT d; "["; e$; "]"
RESTORE more
READ f$, g: PRINT f$; g
RESTORE
READ a: PRINT a
RESTORE nums
FOR i = 1 TO 3: READ v%: PRINT v%;: NEXT: PRINT
RESTORE strings
READ s1$, s2$, s3$, s4$
PRINT "["; s1$; "]["; s2$; "]["; s3$; "]["; s4$; "]"
READ n1, n2, n3: PRINT n1; n2; n3
DATA 1, hello, 2.5
nums:
DATA 4, 5.5, 6.5
DATA 7,  spaced out  
more:
DATA "quoted, comma", 3
strings:
DATA "",  , "a b" , x
DATA &H10, -1.5E2, .5