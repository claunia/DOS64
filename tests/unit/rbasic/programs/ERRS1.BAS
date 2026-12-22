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
' ON ERROR GOTO: RESUME NEXT, RESUME to a line, ERR and ERL after them, ERROR n, ON ERROR GOTO 0
ON ERROR GOTO handler
10 PRINT "start"
20 x = 1 / 0: PRINT "same line"
PRINT "after"; ERR; ERL
30 ERROR 57
PRINT "e57"
a$ = STRING$(-1, "a")
40 PRINT "at 40"; ERR; ERL
ERROR 200
y% = 40000
50 ON ERROR GOTO 0
PRINT "done"; ERR; ERL
END
handler:
PRINT "err"; ERR; "erl"; ERL
IF ERR = 5 THEN RESUME 40
RESUME NEXT