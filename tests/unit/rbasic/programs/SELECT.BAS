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
' SELECT CASE with values, ranges, IS, lists and strings
FOR i = -1 TO 7
    SELECT CASE i
        CASE 0
            PRINT i; "zero"
        CASE 1, 2
            PRINT i; "one or two"
        CASE 3 TO 4
            PRINT i; "three to four"
        CASE IS > 5
            PRINT i; "more than five"
        CASE ELSE
            PRINT i; "else"
    END SELECT
NEXT
FOR k = 1 TO 4
    READ w$
    SELECT CASE w$
        CASE "apple", "pear"
            PRINT w$; " fruit"
        CASE "a" TO "m"
            PRINT w$; " a to m"
        CASE IS >= "z"
            PRINT w$; " z"
    END SELECT
NEXT
DATA apple,cat,zoo,nothing
SELECT CASE 2.5
    CASE 2 TO 3: PRINT "between"
END SELECT
SELECT CASE 10
    CASE 1 TO 5, 8 TO 12, IS < 0: PRINT "list"
END SELECT
x = 3
SELECT CASE x * 2
    CASE x + 3: PRINT "x + 3"
    CASE x + x: PRINT "x + x"
END SELECT