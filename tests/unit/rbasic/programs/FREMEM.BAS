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
' FRE(-1), the memory left for arrays, and FRE(-2), the stack left, as QBasic 1.1 gave them; the string space's
' FRE("") and FRE(0) are RBASIC's own size, and are not printed
DECLARE SUB R (n)
s& = FRE(""): s& = FRE(0): PRINT FRE(-1); FRE(-2)
DIM a%(9999)
s& = FRE(""): s& = FRE(0): PRINT FRE(-1); FRE(-2)
REDIM b#(999)
PRINT FRE(-1)
R 3
SUB R (n)
PRINT "R"; n; FRE(-2)
IF n > 0 THEN R n - 1
END SUB