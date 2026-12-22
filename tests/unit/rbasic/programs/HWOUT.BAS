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
' OUT and INP: the DAC's colours written and read back, and the palette registers, in SCREEN 13, 12 and 0
DEFINT A-Z
SCREEN 13
OUT &H3C7, 4: r$ = "DAC4" + STR$(INP(&H3C9)) + STR$(INP(&H3C9)) + STR$(INP(&H3C9))
OUT &H3C8, 1: OUT &H3C9, 63: OUT &H3C9, 32: OUT &H3C9, 7
OUT &H3C7, 1: r$ = r$ + " DAC1" + STR$(INP(&H3C9)) + STR$(INP(&H3C9)) + STR$(INP(&H3C9))
r$ = r$ + " W" + STR$(INP(&H3C8))
PALETTE 2, 21 + 256 * 42& + 65536 * 63
OUT &H3C7, 2: r$ = r$ + " PAL2" + STR$(INP(&H3C9)) + STR$(INP(&H3C9)) + STR$(INP(&H3C9))
SCREEN 12
OUT &H3C7, 7: s$ = "S12 DAC7" + STR$(INP(&H3C9)) + STR$(INP(&H3C9)) + STR$(INP(&H3C9))
x = INP(&H3DA): OUT &H3C0, &H21: s$ = s$ + " AC1" + STR$(INP(&H3C1)): x = INP(&H3DA): OUT &H3C0, &H20
SCREEN 0
OUT &H3C7, 20: t$ = "S0 DAC20" + STR$(INP(&H3C9)) + STR$(INP(&H3C9)) + STR$(INP(&H3C9))
OUT &H3C4, 2: t$ = t$ + " SEQ2" + STR$(INP(&H3C5))
OUT &H3CE, 6: t$ = t$ + " GC6" + STR$(INP(&H3CF))
OUT &H3D4, &HA: t$ = t$ + " CUR" + STR$(INP(&H3D5))
WAIT &H3DA, 8
PRINT r$: PRINT s$: PRINT t$: PRINT "INP"; INP(&H64); INP(&H2F8 + 1000)