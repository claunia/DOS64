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
' The screen's statements checked through what they leave on it: COLOR, LOCATE, VIEW PRINT, WIDTH
WIDTH 40
PRINT "forty"
w1$ = STR$(POS(0)) + STR$(CSRLIN)
PRINT 1, 2, 3
w2$ = STR$(POS(0)) + STR$(CSRLIN) + STR$(SCREEN(2, 15))
WIDTH 80
CLS
COLOR 14, 1
PRINT "yellow";
COLOR 7, 0
PRINT SCREEN(1, 1); SCREEN(1, 1, 1); SCREEN(1, 8, 1)
LOCATE 2, 10: PRINT "at 2,10"; CSRLIN; POS(0)
LOCATE , 3: PRINT "col3"
LOCATE 4, 70: PRINT "1234567890abcdef"
VIEW PRINT 6 TO 8
CLS
PRINT "v1": PRINT "v2": PRINT "v3": PRINT "v4"
VIEW PRINT
LOCATE 9, 1: PRINT CSRLIN; POS(0)
PRINT "tab"; TAB(20); "x"; SPC(3); "y"
PRINT 1, 2, "three"
PRINT w1$; w2$
SCREEN 0, , 1, 0
PRINT "page 1"
SCREEN 0, , 0, 0
PCOPY 0, 2
PRINT "copied"; CSRLIN
END