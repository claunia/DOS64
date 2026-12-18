# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# CMake platform module for DOS64, found through the SDK's toolchain file, and among the modules of DOS64's own CMake in
# \DEV\SHARE\CMAKE (D125).
#
# Programs are .exe files starting at dos64_start, DLLs are .dll files starting at dos64_dll_start with an import
# library next to them, both from libdos64. DOS64 is set, and neither WIN32 nor UNIX is.

set(DOS64 1)

set(CMAKE_EXECUTABLE_SUFFIX ".exe")
set(CMAKE_STATIC_LIBRARY_PREFIX "lib")
set(CMAKE_STATIC_LIBRARY_SUFFIX ".a")
set(CMAKE_SHARED_LIBRARY_PREFIX "")
set(CMAKE_SHARED_LIBRARY_SUFFIX ".dll")
set(CMAKE_SHARED_MODULE_PREFIX "")
set(CMAKE_SHARED_MODULE_SUFFIX ".dll")
set(CMAKE_IMPORT_LIBRARY_PREFIX "lib")
set(CMAKE_IMPORT_LIBRARY_SUFFIX ".dll.a")
set(CMAKE_FIND_LIBRARY_PREFIXES "lib" "")
set(CMAKE_FIND_LIBRARY_SUFFIXES ".dll.a" ".a" ".lib")
set(CMAKE_LINK_LIBRARY_SUFFIX "")
set(CMAKE_DL_LIBS "")

set_property(GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS TRUE)

# clang links programs with crt1.o and DLLs with dllcrt1.o, from the C library, and both with the runtime libraries
# (D123). MODULE libraries are drivers: they start at DriverEntry, import from the kernel through dos64krnl.lib, and get
# neither the C library, which makes syscalls and uses the vector registers, nor its start-up code.
set(CMAKE_SHARED_MODULE_SUFFIX ".sys")

foreach(lang C CXX)
    string(CONCAT CMAKE_${lang}_CREATE_SHARED_LIBRARY
                  "<CMAKE_${lang}_COMPILER> <CMAKE_SHARED_LIBRARY_${lang}_FLAGS> <LANGUAGE_COMPILE_FLAGS> <LINK_FLAGS> "
                  "-shared -o <TARGET> -Wl,--out-implib,<TARGET_IMPLIB> <OBJECTS> <LINK_LIBRARIES>")
    string(CONCAT CMAKE_${lang}_CREATE_SHARED_MODULE
                  "<CMAKE_${lang}_COMPILER> <LANGUAGE_COMPILE_FLAGS> <LINK_FLAGS> -shared -nostdlib "
                  "-Wl,--entry,DriverEntry -Wl,--subsystem,native -o <TARGET> <OBJECTS> <LINK_LIBRARIES> "
                  "-ldos64krnl")
endforeach()