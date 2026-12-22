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
' SETMEM moves the top of the far heap, and FRE(-1) with it: printed as differences, as the heap's size is the PC's
top& = SETMEM(0): f& = FRE(-1)
PRINT "top less free"; top& - f&
PRINT "give 2048"; top& - SETMEM(-2048); f& - FRE(-1)
PRINT "take 2048"; top& - SETMEM(2048); f& - FRE(-1)
PRINT "past the top"; top& - SETMEM(1)
PRINT "give 1"; top& - SETMEM(-1)
PRINT "give 15"; top& - SETMEM(-15)
PRINT "give 17"; top& - SETMEM(-17)
PRINT "take all"; top& - SETMEM(100000)
PRINT "give 100000"; top& - SETMEM(-100000); f& - FRE(-1)
PRINT "take 50000"; top& - SETMEM(50000)
x& = SETMEM(-1000000): PRINT "give all"; FRE(-1); x& - FRE(-1)
PRINT "again"; SETMEM(0) - x&; SETMEM(-16) - x&
PRINT "take all"; top& - SETMEM(1000000); f& - FRE(-1)
REDIM b(1000) AS DOUBLE
PRINT "array"; top& - SETMEM(0); f& - FRE(-1)
x& = SETMEM(-1000000): PRINT "give all"; FRE(-1); x& - FRE(-1)
x& = SETMEM(1000000)
ERASE b
PRINT "erased"; f& - FRE(-1)
ON ERROR GOTO h
e = 0: y& = SETMEM(2.5E+09): PRINT "overflow"; e
END
h: e = ERR: RESUME NEXT