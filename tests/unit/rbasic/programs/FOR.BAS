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
' FOR and NEXT: steps, counts, the variable after the loop
FOR i = 1 TO 3: PRINT i;: NEXT: PRINT i
FOR i = 3 TO 1 STEP -1: PRINT i;: NEXT i: PRINT i
FOR i = 5 TO 1: PRINT "never": NEXT: PRINT i
FOR i% = 1 TO 10 STEP 4: PRINT i%;: NEXT: PRINT i%
FOR x! = 0 TO 1 STEP .1: n = n + 1: NEXT: PRINT n; x!
n = 0: FOR x# = 0 TO 1 STEP .1: n = n + 1: NEXT: PRINT n; x#
n = 0: FOR x! = 1 TO 0 STEP -.1: n = n + 1: NEXT: PRINT n; x!
n = 0: FOR x! = 0 TO .3 STEP .1: n = n + 1: NEXT: PRINT n; x!
n = 0: FOR x# = 0 TO .3 STEP .1: n = n + 1: NEXT: PRINT n; x#
n = 0: FOR x! = 0 TO 2 STEP 1 / 3: n = n + 1: NEXT: PRINT n; x!
n = 0: FOR x = 1 TO 2 STEP .7: PRINT x;: NEXT: PRINT x
n = 0: FOR i% = 1 TO 3 STEP .6: PRINT i%;: n = n + 1: IF n > 5 THEN EXIT FOR
NEXT: PRINT
FOR i = 1 TO 2: FOR j = 1 TO 2: PRINT i; j;: NEXT j, i: PRINT
lim = 3: FOR i = 1 TO lim: lim = 1: PRINT i;: NEXT: PRINT
s = 1: FOR i = 1 TO 4 STEP s: s = 2: PRINT i;: NEXT: PRINT
FOR i = 1 TO 5: IF i = 3 THEN i = 4
PRINT i;: NEXT: PRINT
FOR l& = 2147483645 TO 2147483646: PRINT l&;: NEXT: PRINT
FOR i = 1 TO 3: NEXT i: PRINT "next i"; i