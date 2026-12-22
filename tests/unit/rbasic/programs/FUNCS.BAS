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
' FUNCTIONs: strings, recursion over strings, STATIC functions, side effects in expressions
PRINT reverse$("abcdef"); " "; repeat$("ab", 3)
PRINT count; count; count
PRINT gcd(1071, 462); gcd(17, 5)
a = 1: PRINT bump(a) + bump(a); a
PRINT LEN(reverse$(STRING$(40, "x")))
x$ = "q": x$ = x$ + reverse$(x$ + "rs"): PRINT x$
PRINT power#(2, 10); power#(1.5, 3)
FUNCTION reverse$ (s$)
    IF LEN(s$) <= 1 THEN reverse$ = s$ ELSE reverse$ = reverse$(MID$(s$, 2)) + LEFT$(s$, 1)
END FUNCTION
FUNCTION repeat$ (s$, n)
    r$ = ""
    FOR i = 1 TO n: r$ = r$ + s$: NEXT
    repeat$ = r$
END FUNCTION
FUNCTION count STATIC
    c = c + 1
    count = c
END FUNCTION
FUNCTION gcd (a, b)
    IF b = 0 THEN gcd = a ELSE gcd = gcd(b, a MOD b)
END FUNCTION
FUNCTION bump (v)
    v = v + 1
    bump = v
END FUNCTION
FUNCTION power# (b#, e%)
    p# = 1
    FOR i% = 1 TO e%: p# = p# * b#: NEXT
    power# = p#
END FUNCTION