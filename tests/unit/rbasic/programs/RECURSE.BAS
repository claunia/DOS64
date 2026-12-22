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
' Recursion, local variables, STATIC locals and STATIC procedures
PRINT fact(10); fib(15)
CALL hanoi(3, "A", "C", "B")
PRINT
CALL counter: CALL counter: CALL counter
CALL keeps: CALL keeps
PRINT depth(1)
FUNCTION fact (n)
    IF n <= 1 THEN fact = 1 ELSE fact = n * fact(n - 1)
END FUNCTION
FUNCTION fib (n)
    IF n < 2 THEN fib = n: EXIT FUNCTION
    fib = fib(n - 1) + fib(n - 2)
END FUNCTION
SUB hanoi (n, from$, to$, via$)
    IF n = 0 THEN EXIT SUB
    hanoi n - 1, from$, via$, to$
    PRINT from$; to$; " ";
    hanoi n - 1, via$, to$, from$
END SUB
SUB counter
    STATIC c
    DIM l
    c = c + 1: l = l + 1
    PRINT c; l
END SUB
SUB keeps STATIC
    k = k + 5
    DIM arr(2)
    arr(1) = arr(1) + 1
    PRINT k; arr(1)
END SUB
FUNCTION depth (n)
    IF n < 50 THEN depth = depth(n + 1) ELSE depth = n
END FUNCTION