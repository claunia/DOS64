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
rem The m32-vmhgfs scenario's steps on DOS64, in VMware: the shared folder m32 as drive V:, the host's root as W:, and
rem the directory Tree of m32 by VMware's URL form as U:.
echo ---- DEVLOAD
DEVLOAD C:\DOS64\VMHGFS.IFS
echo ---- NET CONFIG
NET CONFIG
echo ---- NET VIEW
NET VIEW .host:
echo ---- NET USE
NET USE V: .host:/m32
NET USE W: .host:/
NET USE
echo ---- DIR V
DIR V:\
echo ---- DIR /S
DIR /S /B V:\Tree
echo ---- TYPE
TYPE "V:\Long file name.txt"
echo ---- COPY FROM HOST
COPY "V:\Long file name.txt" C:\FROMHOST.TXT
TYPE C:\FROMHOST.TXT
echo ---- COPY TO HOST
COPY C:\DOS64\VMHGFS.IFS "V:\Copied from DOS64.IFS"
echo ---- XCOPY FROM HOST
XCOPY V:\Tree C:\TREE\ /S /E
DIR /S /B C:\TREE
echo ---- XCOPY TO HOST
XCOPY C:\TREE "V:\Tree back\" /S /E
echo ---- MD REN DEL RD
MD "V:\New Folder"
COPY C:\FROMHOST.TXT "V:\New Folder\a.txt"
REN "V:\New Folder\a.txt" "renamed file.txt"
DIR "V:\New Folder"
DEL "V:\New Folder\renamed file.txt"
RD "V:\New Folder"
MD "V:\Kept folder"
echo ---- ATTRIB
ATTRIB +R V:\RO.TXT
ATTRIB V:\RO.TXT
echo ---- DIR W
DIR W:\
TYPE W:\m32\RO.TXT
echo ---- VMWARE URL
NET VIEW vmware://
NET USE U: vmware://m32/Tree
DIR /B U:\
NET USE U: /DELETE
echo ---- NET USE DELETE
NET USE V: /DELETE
NET USE W: /DELETE
NET USE
echo ---- DONE