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
rem VBOXTEST: the m32-vboxsf scenario's steps, run by AUTOEXEC.BAT, each told on AUX (COM1) for vm.sh to read.
echo [vboxtest] start>AUX
devload C:\DOS64\VBOXSF.IFS
call C:\RUN.BAT net config
call C:\RUN.BAT net view vboxsf://
call C:\RUN.BAT net use X: vboxsf://projects
call C:\RUN.BAT net use
call C:\RUN.BAT dir X:\
call C:\RUN.BAT dir "X:\Sub Dir" /s
call C:\RUN.BAT dir X:\case
call C:\RUN.BAT dir X:\many /w
call C:\RUN.BAT type "X:\Long file name.txt"
call C:\RUN.BAT type "X:\sub dir\deeper level\DEEP FILE.TXT"
call C:\RUN.BAT type X:\case\name.txt
call C:\RUN.BAT copy X:\large.bin C:\LARGE.BIN
call C:\RUN.BAT copy C:\LARGE.BIN "X:\Copied back.bin"
call C:\RUN.BAT fc /b X:\large.bin "X:\Copied back.bin"
call C:\RUN.BAT copy C:\COMMAND.COM X:\
call C:\RUN.BAT xcopy "X:\Sub Dir" "C:\From host" /s /e /i
call C:\RUN.BAT dir "C:\From host" /s
call C:\RUN.BAT xcopy "C:\From host" "X:\From DOS64" /s /e /i
call C:\RUN.BAT md "X:\New folder made by DOS64"
echo Written by DOS64.> "X:\New folder made by DOS64\note.txt"
call C:\RUN.BAT ren "X:\New folder made by DOS64\note.txt" "renamed note.txt"
call C:\RUN.BAT dir "X:\New folder made by DOS64"
call C:\RUN.BAT attrib +r "X:\New folder made by DOS64\renamed note.txt"
call C:\RUN.BAT attrib "X:\New folder made by DOS64\*.*"
call C:\RUN.BAT del "X:\New folder made by DOS64\renamed note.txt"
call C:\RUN.BAT attrib -r "X:\New folder made by DOS64\renamed note.txt"
copy "X:\New folder made by DOS64\renamed note.txt" "X:\Kept note.txt" > NUL
call C:\RUN.BAT del "X:\New folder made by DOS64\renamed note.txt"
call C:\RUN.BAT rd "X:\New folder made by DOS64"
call C:\RUN.BAT md X:\TEMPDIR
call C:\RUN.BAT rd X:\TEMPDIR
call C:\RUN.BAT net use R: vboxsf://readonly
call C:\RUN.BAT type "R:\Read me.txt"
call C:\RUN.BAT copy C:\COMMAND.COM R:\
call C:\RUN.BAT net use R: /delete
call C:\RUN.BAT net use X: /delete
echo [vboxtest] done>AUX