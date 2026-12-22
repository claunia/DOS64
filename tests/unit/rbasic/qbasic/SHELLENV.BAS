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
' ENVIRON's changes in SHELL's command's environment, into C:\OUT\FIX3.TXT. AUTOEXEC.BAT sets RBFIX and RBPAD
' to 40 characters each first, as QBasic has no room for more than the environment it was given.
ON ERROR GOTO EH
ENVIRON "RBFIX=hello"
ENVIRON "RBPAD="
ENVIRON "RBNEW=abc"
SHELL "SET > C:\OUT\FIX3.TXT"
PRINT "DONE3"
SYSTEM
EH:
OPEN "C:\OUT\FIX3E.TXT" FOR APPEND AS #2: PRINT #2, "ERR"; ERR: CLOSE #2
RESUME NEXT