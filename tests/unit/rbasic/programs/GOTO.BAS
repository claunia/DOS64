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
' GOTO, GOSUB and RETURN, ON GOTO and ON GOSUB, line numbers and labels
GOTO 20
10 PRINT "ten": GOTO 30
20 PRINT "twenty": GOTO 10
30 GOSUB sub1: PRINT "back"
GOSUB 40
FOR k = 0 TO 4
    ON k GOTO a1, a2, a3
    PRINT k; "fell through"
    GOTO nextk
a1: PRINT k; "a1": GOTO nextk
a2: PRINT k; "a2": GOTO nextk
a3: PRINT k; "a3"
nextk:
NEXT
x = 2.5: ON x GOSUB g1, g2, g3: PRINT "after on gosub"
x = 3.5: ON x GOSUB g1, g2, g3, g4
x = 255: ON x GOTO a1: PRINT "255 falls"
GOSUB 50
PRINT "end"
END
sub1: PRINT "in sub1": RETURN
40 PRINT "forty": GOSUB 45: PRINT "back in forty": RETURN
45 PRINT "forty five": RETURN
50 PRINT "fifty": RETURN 60
PRINT "not here"
60 PRINT "sixty"
END
g1: PRINT "g1": RETURN
g2: PRINT "g2": RETURN
g3: PRINT "g3": RETURN
g4: PRINT "g4": RETURN