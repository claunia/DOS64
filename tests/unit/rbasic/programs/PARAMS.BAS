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
' SUB and FUNCTION parameters: by reference, copies of expressions, arrays and records
TYPE pair
    a AS INTEGER
    b AS INTEGER
END TYPE
DIM r AS pair
x = 1: CALL inc(x): PRINT x
CALL inc((x)): PRINT x
inc x: PRINT x
inc (x): PRINT x
CALL inc(x + 0): PRINT x
y% = 5: CALL inci(y%): PRINT y%
DIM a(3): a(2) = 10
CALL inc(a(2)): PRINT a(2)
CALL fill(a()): PRINT a(0); a(3)
r.a = 1: CALL swapper(r): PRINT r.a; r.b
CALL inci(r.a): PRINT r.a
s$ = "abc": CALL addx(s$): PRINT s$
CALL addx(s$ + "!"): PRINT s$
PRINT twice(4); twice(x); x
PRINT hyp#(3, 4)
z = 1: PRINT side(z); z
PRINT upper$("mixed Case")
CALL noargs
SUB inc (v)
    v = v + 1
END SUB
SUB inci (v AS INTEGER)
    v = v * 2
END SUB
SUB fill (arr())
    FOR i = LBOUND(arr) TO UBOUND(arr): arr(i) = i + 100: NEXT
END SUB
SUB swapper (p AS pair)
    p.b = p.a: p.a = 7
END SUB
SUB addx (t$)
    t$ = t$ + "x"
END SUB
FUNCTION twice (n)
    twice = n * 2
END FUNCTION
FUNCTION hyp# (a#, b#)
    hyp# = SQR(a# * a# + b# * b#)
END FUNCTION
FUNCTION side (n)
    n = n + 10
    side = n
END FUNCTION
FUNCTION upper$ (t$)
    upper$ = UCASE$(t$)
END FUNCTION
SUB noargs
    PRINT "no arguments"
    EXIT SUB
    PRINT "never"
END SUB