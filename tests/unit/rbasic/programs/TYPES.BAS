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
' Types, suffixes and DEFtype ranges
DEFINT I-K
DEFLNG L
DEFDBL D
DEFSTR S
i = 2.5: PRINT i; i%
j = 3.5: PRINT j; -j
l = 100000: PRINT l; l&
d = 1 / 3: PRINT d; d#
s = "str": PRINT s; s$
x = 1 / 3: PRINT x; x!
x% = 7: PRINT x; x%
a! = 1.1: a# = 2.2: PRINT a!; a#
PRINT 1 / 3; 1# / 3; 2 ^ .5
k& = 70000: PRINT k&; k
i = -2.5: PRINT i
l = -3.5: PRINT l
a! = 1 / 3: PRINT a! = 1 / 3; a! * 3
y = 1.1: PRINT y * y = 1.21; y * y
z# = 1.1: PRINT z#
z# = 1.1#: PRINT z#
PRINT CINT(2.5); CINT(3.5); CLNG(-2.5); CSNG(1# / 3); CDBL(1 / 3)
PRINT 5 \ 2; 5 MOD 3; -5 MOD 3; 7.5 \ 2; 2 ^ 3; 32767 + 1&