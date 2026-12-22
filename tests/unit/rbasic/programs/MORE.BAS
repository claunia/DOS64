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
' Nested records, SWAP, REDIM SHARED, LEN, CONST in expressions
TYPE inner
    v AS INTEGER
    s AS STRING * 3
END TYPE
TYPE outer
    a AS inner
    b AS inner
    n AS LONG
END TYPE
DIM o(2) AS outer
o(1).a.v = 5: o(1).b.s = "abcd": o(2).n = 123456
PRINT o(1).a.v; o(1).b.s; o(2).n; LEN(o(0))
a$ = "first": b$ = "second": SWAP a$, b$: PRINT a$; " "; b$
x% = 1: y% = 2: SWAP x%, y%: PRINT x%; y%
REDIM SHARED d(3)
CALL grow
PRINT UBOUND(d); d(5)
s$ = "hello": MID$(s$, 2) = "EY": PRINT s$
PRINT LEN(s$); LEN(x%); LEN(o(1)); LEN(o(1).a); LEN(z#)
z = q + 1: PRINT z; q
CONST k = 5
PRINT k * 2; -k; k \ 2
SUB grow
    REDIM d(6)
    d(5) = 55
END SUB