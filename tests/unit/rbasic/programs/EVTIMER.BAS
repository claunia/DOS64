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
' ON TIMER: SLEEP woken by the event, TIMER STOP and OFF, the event held while its handler runs
ON TIMER(1) GOSUB tick
TIMER ON
t0! = TIMER
SLEEP 10
el! = TIMER - t0!
PRINT "ticks"; n
IF el! < 3 THEN PRINT "woken" ELSE PRINT "slept"
TIMER STOP
t0! = TIMER: n = 0
DO: LOOP UNTIL TIMER - t0! > 1.5
PRINT "stopped"; n
TIMER ON
PRINT "on"; n
TIMER OFF
t0! = TIMER: n = 0
DO: LOOP UNTIL TIMER - t0! > 1.5
PRINT "off"; n
TIMER ON
PRINT "on again"; n
TIMER OFF
ON TIMER(1) GOSUB slow
TIMER ON
t0! = TIMER: n = 0
DO: LOOP UNTIL TIMER - t0! > 3.5
TIMER OFF
PRINT "nested"; bad; "many"; n >= 2
END
tick: n = n + 1: RETURN
slow: n = n + 1: depth = depth + 1: IF depth > 1 THEN bad = 1
t1! = TIMER: DO: LOOP UNTIL TIMER - t1! > 1.5
depth = depth - 1
RETURN