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
' IF in one line and in blocks
FOR i = 1 TO 4
    IF i = 1 THEN PRINT "one" ELSE PRINT "not one";
    IF i > 2 THEN PRINT " big": x = x + i ELSE IF i = 2 THEN PRINT " two" ELSE PRINT
    IF i = 1 THEN
        PRINT "block one"
    ELSEIF i = 2 THEN
        PRINT "block two"
    ELSEIF i = 3 THEN
        PRINT "block three"
    ELSE
        PRINT "block other"
    END IF
NEXT
PRINT x
IF x THEN PRINT "true"
IF 0 THEN PRINT "never" ELSE PRINT "zero is false"
IF .5 THEN PRINT "half is true"
IF "a" < "b" THEN PRINT "strings compare"
IF x = 7 GOTO seven
PRINT "skipped"
seven: PRINT "at seven"
IF x THEN 100 ELSE PRINT "no"
PRINT "skipped too"
100 PRINT "line 100"
IF x = 7 AND i = 5 THEN PRINT "and"
IF x = 1 OR i = 5 THEN PRINT "or"
IF NOT x = 7 THEN PRINT "not" ELSE PRINT "not not"
IF x THEN
END IF
PRINT -(1 = 1); 1 < 2; "b" > "a"