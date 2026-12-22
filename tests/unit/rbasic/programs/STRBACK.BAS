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
' A POKE over the two bytes before a string's characters, QBasic's back pointer to its descriptor: FRE("") finds the
' string space corrupt
a$ = "HELLO" + ""
p = SADD(a$)
POKE p - 2, 0
POKE p - 1, 0
PRINT "a$ "; a$
PRINT "fre";
PRINT FRE("")
PRINT "never"