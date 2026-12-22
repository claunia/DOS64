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
' PRINT: separators, zones, TAB and SPC, numbers' spaces, long lines
PRINT 1; 2; -3; 0; 1.5; -.25
PRINT "a"; "b", "c"
PRINT 1, 2, 3, 4, 5, 6
PRINT "x",, "y"
PRINT 123456789, 1E+20, 1D-20, 100000
PRINT TAB(10); "ten"; TAB(5); "five"
PRINT SPC(3); "three"; SPC(0); "zero"
PRINT "a";
PRINT "b"
PRINT 1;
PRINT
PRINT STRING$(75, "-"); "abcdefghij"
PRINT STRING$(76, "-"); 12345
PRINT STRING$(70, "-"),
PRINT "next"
PRINT "z"; TAB(90); "far"
PRINT 2 ^ 31; -32768; 32767; 1 / 7#
PRINT "end", 
PRINT
PRINT -0; 1E+16; 1E-5; .001