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
' PRINT USING's formats on the screen, and WRITE
PRINT USING "###.##"; 3.14159; -2.5; 1234.5
PRINT USING "+#.#^^^^"; 12345
PRINT USING "**$#,###.##"; 1234.5
PRINT USING "!"; "hello"; "world"
PRINT USING "&-&"; "ab"; "cd"
PRINT USING "\   \|"; "abcdefgh"
PRINT USING "## items at $$#.##"; 3; 4.5;
PRINT "<"
PRINT USING "_#_##"; 7
a$ = "#.#"
PRINT USING a$; .25; .35; .45
WRITE 1, "two", 3.5, -4
WRITE
WRITE "end"
END