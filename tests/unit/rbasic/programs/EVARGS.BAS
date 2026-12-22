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
' The numbers ON TIMER, ON KEY, ON PLAY, ON COM and ON STRIG take, and KEY(0)
ON ERROR GOTO e
PRINT "timer0"; : ON TIMER(0) GOSUB x
PRINT "timer86400"; : ON TIMER(86400) GOSUB x
PRINT "timer86401"; : ON TIMER(86401) GOSUB x
PRINT "key0"; : KEY(0) ON
PRINT "key26"; : ON KEY(26) GOSUB x
PRINT "key31"; : ON KEY(31) GOSUB x
PRINT "key32"; : ON KEY(32) GOSUB x
PRINT "play0"; : ON PLAY(0) GOSUB x
PRINT "play32"; : ON PLAY(32) GOSUB x
PRINT "play33"; : ON PLAY(33) GOSUB x
PRINT "com1"; : ON COM(1) GOSUB x: COM(1) ON
PRINT "com3"; : ON COM(3) GOSUB x
PRINT "strig0"; : ON STRIG(0) GOSUB x: STRIG(0) ON
PRINT "strig1"; : ON STRIG(1) GOSUB x
PRINT "strig8"; : ON STRIG(8) GOSUB x
PRINT "pen"; : ON PEN GOSUB x: PEN ON
PRINT "key0off"; : KEY(0) OFF
PRINT "timerneg"; : ON TIMER(-1) GOSUB x
PRINT "keyneg"; : KEY(-1) ON
PRINT "ok"
END
x: RETURN
e: PRINT " err"; ERR: RESUME NEXT