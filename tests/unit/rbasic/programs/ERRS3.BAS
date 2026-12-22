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
' ON ERROR in a SUB with the module's label, RESUME to a label out of a SUB, GOSUB in a handler, SELECT CASE
DECLARE SUB s ()
DECLARE SUB u ()
CALL s
PRINT "after s"; ERR
ON ERROR GOTO h2
CALL u
PRINT "not here"
back: PRINT "back"; ERR
ON ERROR GOTO h3
FOR i = 1 TO 3
  IF i = 2 THEN ERROR 61
  PRINT "i"; i
NEXT
SELECT CASE 1 / 0
CASE 0: PRINT "case 0"
CASE ELSE: PRINT "case else"
END SELECT
PRINT "end"
END
h: PRINT "h"; ERR: RESUME NEXT
h2: PRINT "h2"; ERR: RESUME back
h3: PRINT "h3"; ERR; : GOSUB g: RESUME NEXT
g: PRINT " g": RETURN
SUB s
ON ERROR GOTO h
x = 1 / 0
PRINT "in s"
END SUB
SUB u
ERROR 70
PRINT "in u"
END SUB