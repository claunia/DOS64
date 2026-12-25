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
rem RUN command [arguments]: runs a command, its output and its exit code told on AUX (COM1) between "$" lines.
%1 %2 %3 %4 %5 %6 %7 %8 %9 > C:\OUT.TXT
set code=%? %_?
echo $ %1 %2 %3 %4 %5 %6 %7 %8 %9>AUX
type C:\OUT.TXT>AUX
echo $ exit %code% (program, internal)>AUX