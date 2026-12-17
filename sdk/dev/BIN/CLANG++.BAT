@echo off
:: SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
::
:: This file is part of DOS64.
:: Copyright (c) 2026 Natalia Portillo.
::
:: Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
:: <https://llvm.org/LICENSE.txt> for the license and its exceptions.
::
:: clang++: clang in C++ mode, as DOS has no links to give one program two names.
%@path[%_batchname]CLANG.EXE --driver-mode=g++ %$