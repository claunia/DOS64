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
' FOR with steps known only when it runs, LONG and DOUBLE variables, GOSUB in loops
s = -2: FOR i = 10 TO 1 STEP s: PRINT i;: NEXT: PRINT i
s = 1.5: FOR i& = 1 TO 5 STEP s: PRINT i&;: NEXT: PRINT i&
FOR d# = 1 TO 2 STEP .25: PRINT d#;: NEXT: PRINT d#
FOR x! = 1 TO 2 STEP .3: PRINT x!;: NEXT: PRINT x!
FOR x! = 2 TO 1 STEP -.3: PRINT x!;: NEXT: PRINT x!
FOR i = 1 TO 3: GOSUB 100: NEXT: PRINT
s = 0: FOR i = 1 TO 2: FOR j = i TO 3: s = s + j: NEXT j, i: PRINT s
END
100 PRINT i * i;: RETURN