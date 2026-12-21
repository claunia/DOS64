@echo off
:: SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
::
:: This file is part of DOS64.
:: Copyright (c) 2026 Natalia Portillo.
::
:: Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
:: <https://llvm.org/LICENSE.txt> for the license and its exceptions.
::
:: Puts the DOS64 SDK's compilers and tools, in BIN beside this file, on the PATH, once however often it runs, and
:: has NASM find dos64.inc in INCLUDE beside it.
set _DEVBIN=%@path[%_batchname]BIN
if "%PATH%" == "" set PATH=%_DEVBIN%
if %@index[;%@upper[%PATH%];,;%@upper[%_DEVBIN%];] == -1 set PATH=%PATH%;%_DEVBIN%
set _DEVBIN=
set NASMENV=-I%@path[%_batchname]INCLUDE\