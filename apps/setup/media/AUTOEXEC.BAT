@ECHO OFF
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
:: The AUTOEXEC.BAT of DOS64's USB and DVD images. On the DVD, which cannot be
:: written, TEMP and TMP go to the RAM drive CONFIG.SYS makes, found by its
:: label. Start installation runs SETUP; the live demonstration tells how to.
FOR %%D IN (D E F G H I J K L M N O P Q R S T U V W X Y Z) DO IF "%@LABEL[%%D:]" == "RAMDRIVE" SET TEMP=%%D:\
IF NOT "%TEMP%" == "" SET TMP=%TEMP%
:: The additional programs, such as SQLITE3, on the drive DOS64 started from.
PATH %PATH%;%_BOOT%:\APPS\BIN
IF "%CONFIG%" == "INSTALL" GOTO INSTALL
ECHO.
ECHO Welcome to DOS64, started from its live medium.
ECHO Type SETUP to install DOS64 on this computer.
ECHO.
GOTO END
:INSTALL
SETUP
:END