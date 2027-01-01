# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The lists of the files the SDK's optional libraries have in \DEV (D533), NAME.LST, a path a line: DEV\INCLUDE,
# DEV\LIB, DEV\BIN and DEV\DOCS are the sysroot's include, lib, bin
# and share\docs.

# Reads <list_file>, when there is one, into <out>, as paths of the sysroot.
function(sdk_library_files list_file out)
    set(files "")

    if(EXISTS "${list_file}")
        file(STRINGS "${list_file}" files)
        list(TRANSFORM files REPLACE "\\\\" "/")
        list(TRANSFORM files REPLACE "^DEV/INCLUDE/" "include/")
        list(TRANSFORM files REPLACE "^DEV/LIB/" "lib/")
        list(TRANSFORM files REPLACE "^DEV/BIN/" "bin/")
        list(TRANSFORM files REPLACE "^DEV/DOCS/" "share/docs/")
    endif()

    set(${out} "${files}" PARENT_SCOPE)
endfunction()

# Writes <files>, paths of the sysroot, to <list_file>, only when they changed.
function(sdk_library_write_list list_file files)
    list(TRANSFORM files REPLACE "^include/" "DEV/INCLUDE/")
    list(TRANSFORM files REPLACE "^lib/" "DEV/LIB/")
    list(TRANSFORM files REPLACE "^bin/" "DEV/BIN/")
    list(TRANSFORM files REPLACE "^share/docs/" "DEV/DOCS/")
    list(JOIN files "\n" text)
    string(REPLACE "/" "\\" text "${text}")
    set(have "")

    if(EXISTS "${list_file}")
        file(READ "${list_file}" have)
    endif()

    if(NOT have STREQUAL "${text}\n")
        file(WRITE "${list_file}" "${text}\n")
    endif()
endfunction()