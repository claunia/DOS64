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
' RESUME NEXT after an error in DO WHILE's, WHILE's and ON GOSUB's expressions
ON ERROR GOTO h
d = 0
DO WHILE 1 / d
  PRINT "do body": EXIT DO
LOOP
PRINT "after do"
WHILE 1 / d - 1
  PRINT "while body": d = 1
WEND
PRINT "after while"
d = 0
ON 1 / d GOSUB g
PRINT "after on"
x = 1 / d: PRINT "same line"
PRINT "end"
END
h: PRINT "h"; ERR: RESUME NEXT
g: PRINT "g": RETURN