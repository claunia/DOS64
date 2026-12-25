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
rem Runs the m32-vmhgfs scenario's steps, sends their transcript to COM1 between markers, and powers off.
call C:\VMHGFS.BAT >& C:\VMHGFS.OUT
echo ---- VMHGFS BEGIN > COM1
type C:\VMHGFS.OUT > COM1
echo ---- VMHGFS END > COM1
reboot /p