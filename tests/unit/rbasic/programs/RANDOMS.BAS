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
' RND and RANDOMIZE through the interpreter, PRINT USING with items of both kinds
FOR i = 1 TO 3: PRINT RND;: NEXT: PRINT
RANDOMIZE 5
FOR i = 1 TO 3: PRINT INT(RND * 100);: NEXT: PRINT
PRINT RND(0); RND(-1); RND
PRINT USING "##.## \  \ #,###"; 3.14159; "abcdef"; 12345
PRINT USING "+#.#^^^^"; 1234.5; -0.001
PRINT USING "&!"; "first"; "second";
PRINT " done"
a$ = "Total: $$###.##"
PRINT USING a$; 42.5