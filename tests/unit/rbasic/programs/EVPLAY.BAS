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
' ON PLAY(n): the event as the queue falls below n, PLAY STOP holding it, PLAY OFF losing it
ON PLAY(3) GOSUB refill
PLAY ON
PLAY "MB T255 L64 CDEFGABCDE"
PRINT "queued"; PLAY(0)
DO: LOOP UNTIL PLAY(0) = 0
PRINT "events"; n
ON PLAY(3) GOSUB refill
PLAY STOP
PLAY "MB T255 L64 CDEFGABCDE"
DO: LOOP UNTIL PLAY(0) = 0
PRINT "stopped"; n
PLAY ON
PRINT "on"; n
PLAY OFF
PLAY "MB T255 L64 CDEFGABCDE"
DO: LOOP UNTIL PLAY(0) = 0
PRINT "off"; n
PLAY ON
PRINT "on again"; n
PLAY "MB T255 L64 CDEFG"
DO: LOOP UNTIL PLAY(0) = 0
PRINT "short"; n
END
refill: n = n + 1: RETURN