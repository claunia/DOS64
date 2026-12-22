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
' User events: QBasic 1.1 checks them and stops each with Advanced feature unavailable, which ON ERROR traps
ON ERROR GOTO h
e = 0: ON UEVENT GOSUB u: PRINT "on uevent"; e
e = 0: UEVENT ON: PRINT "uevent on"; e
e = 0: UEVENT STOP: PRINT "uevent stop"; e
e = 0: UEVENT OFF: PRINT "uevent off"; e
e = 0: ON UEVENT GOSUB 0: PRINT "on uevent 0"; e
PRINT "fired"; c
END
h: e = ERR: RESUME NEXT
u: c = c + 1: RETURN