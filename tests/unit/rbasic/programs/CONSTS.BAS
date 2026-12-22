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
' CONST: types from the value or the suffix, expressions, scope
CONST pi = 3.141593, big = 100000, n = 10, half = n / 4
CONST name$ = "rbasic", d# = 1 / 3
CONST mask = &HFF AND NOT 15, neg = -n
PRINT pi; big; n; half; name$; d#
PRINT mask; neg
DIM a(n)
PRINT UBOUND(a)
CALL inner
SUB inner
    CONST loc7 = 7
    PRINT n * 2; loc7
END SUB