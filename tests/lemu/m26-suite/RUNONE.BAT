@echo off
:: SPDX-License-Identifier: GPL-3.0-or-later
::
:: This file is part of DOS64.
:: Copyright (c) 2026 Natalia Portillo.
::
:: This program is free software: you can redistribute it and/or modify
:: it under the terms of the GNU General Public License as published by
:: the Free Software Foundation, either version 3 of the License, or
:: (at your option) any later version.
::
:: This program is distributed in the hope that it will be useful, but
:: WITHOUT ANY WARRANTY; without even the implied warranty of
:: MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
:: General Public License for more details.
::
:: You should have received a copy of the GNU General Public License
:: along with this program. If not, see <https://www.gnu.org/licenses/>.
::
rem RUNONE name [/D]: compiles NAME.BAS, runs it with the keys it reads, and saves its screen.
cls
rbasic /exe %2 %1.BAS > %1.CMP
if exist %1.EXE if "%1" == "INPUT" keystack "12" Enter "x" Enter "3, hello" Enter "4" Enter "5" Enter
if exist %1.EXE if "%1" == "INPUT" keystack "  spaced, line  " Enter
if exist %1.EXE if "%1" == "RANDPR" keystack "7" Enter "40000" Enter "abc" Enter "-7.6" Enter
if exist %1.EXE %1.EXE > %1.ERR
if exist %1.EXE C:\RBSUITE\SAVESCR.EXE %1.SCR
if exist %1.EXE del %1.EXE
echo %1 %2 > AUX