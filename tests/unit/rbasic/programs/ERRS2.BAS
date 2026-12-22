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
' ON ERROR: RESUME again, errors in a SUB and a FUNCTION, ERL in them, RESUME NEXT after an IF's condition
DECLARE SUB s ()
DECLARE SUB t ()
DECLARE FUNCTION f! (x!)
ON ERROR GOTO h
d = 0
100 PRINT 10 / d
CALL s
CALL t
PRINT "f="; f(0)
IF 1 / 0 THEN PRINT "then" ELSE PRINT "else"
PRINT "next"
IF d = 2 THEN x = 1 / 0: PRINT "then2" ELSE PRINT "else2"
PRINT "next2"
IF 1 / 0 THEN
  PRINT "block then"
ELSE
  PRINT "block else"
END IF
PRINT "end"; ERR; ERL
END
h:
PRINT "h"; ERR; ERL;
IF d = 0 THEN d = 2: PRINT : RESUME
PRINT
RESUME NEXT
SUB s
PRINT "in s"
x = 1 / 0
PRINT "after in s"
END SUB
SUB t
7 PRINT "in t"
x = 1 / 0
END SUB
FUNCTION f (x)
f = 1 / x
PRINT "in f"
END FUNCTION