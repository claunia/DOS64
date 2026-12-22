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
rem Compiles each program of RBASIC's suite with RBASIC /EXE in C:\RBSUITE\EXE, and with RBASIC /EXE /D in
rem C:\RBSUITE\EXED, runs it, and keeps beside it what it showed: NAME.CMP, what RBASIC said; NAME.SCR, the screen
rem the program left; NAME.ERR, its run-time error.
C:
cd \RBSUITE
rbasic /exe SAVESCR.BAS > SAVESCR.CMP
cd \RBSUITE\EXE
for %%f in (*.BAS) do call C:\RBSUITE\RUNONE.BAT %@name[%%f]
cd \RBSUITE\EXED
for %%f in (*.BAS) do call C:\RBSUITE\RUNONE.BAT %@name[%%f] /D
cd \RBSUITE