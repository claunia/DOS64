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
' DO and LOOP in every form, WHILE and WEND, EXIT
DO WHILE i < 3: i = i + 1: PRINT i;: LOOP: PRINT
DO UNTIL i = 0: i = i - 1: PRINT i;: LOOP: PRINT
DO: i = i + 1: PRINT i;: LOOP WHILE i < 3: PRINT
DO: i = i - 1: PRINT i;: LOOP UNTIL i <= 0: PRINT
DO WHILE 0: PRINT "never": LOOP
DO: PRINT "once": LOOP UNTIL 1
DO
    i = i + 1
    IF i = 4 THEN EXIT DO
LOOP
PRINT "exit at"; i
WHILE i > 0: PRINT i;: i = i - 1: WEND: PRINT
WHILE 0: PRINT "never": WEND
FOR a = 1 TO 3
    DO
        FOR b = 1 TO 10
            IF b = 2 THEN EXIT FOR
        NEXT
        PRINT a; b;
        EXIT DO
    LOOP
NEXT: PRINT
DO
    DO
        n = n + 1
    LOOP WHILE n MOD 3
    PRINT n;
LOOP UNTIL n >= 9: PRINT