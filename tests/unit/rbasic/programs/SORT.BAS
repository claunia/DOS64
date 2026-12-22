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
' A bubble sort of strings and a sieve of primes: arrays, nested loops, string comparisons, SWAP
DIM w$(7)
FOR i = 0 TO 7: READ w$(i): NEXT
DATA pear, apple, fig, banana, cherry, date, kiwi, apricot
DO
    sorted = -1
    FOR i = 0 TO 6
        IF w$(i) > w$(i + 1) THEN SWAP w$(i), w$(i + 1): sorted = 0
    NEXT
LOOP UNTIL sorted
FOR i = 0 TO 7: PRINT w$(i); " ";: NEXT: PRINT
CONST max = 100
DIM prime%(max)
FOR i = 2 TO max: prime%(i) = -1: NEXT
FOR i = 2 TO SQR(max)
    IF prime%(i) THEN FOR j = i * i TO max STEP i: prime%(j) = 0: NEXT
NEXT
n = 0
FOR i = 2 TO max
    IF prime%(i) THEN PRINT i;: n = n + 1
NEXT
PRINT: PRINT n; "primes"