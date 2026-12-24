#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Makes the images DEBUG's readers' tests read, with the SDK's clang, lld and llvm-objcopy, into this directory, where
# they are committed: the host tests do not have the SDK. Without the C library, so that they stay small. Run it again
# after changing a source, and check the tests' line numbers.
#
#   make-images.sh <directory of the SDK's clang>

set -e

bin=${1:?"usage: make-images.sh <directory of the clang of the SDK>"}
here=$(cd "$(dirname "$0")" && pwd)
cd "$here"

# Paths in the images are this directory's, relative, the same on every computer that makes them.
build() { "$bin/clang" --target=x86_64-pc-dos64 -ffreestanding -nostdlib -fdebug-prefix-map="$here"=. "$@"; }

build -g -O0 -shared lib.c -o lib.dll -Wl,--out-implib,lib.dll.a
# The DLL with its call frame information and none of its other debugging information.
llvm-objcopy --remove-section=.debug_info --remove-section=.debug_abbrev --remove-section=.debug_line \
    --remove-section=.debug_line_str --remove-section=.debug_str --remove-section=.debug_str_offsets \
    --remove-section=.debug_addr lib.dll libframes.dll
build -g -O0 prog.c lib.dll.a -o prog5.exe
build -gdwarf-4 -O0 prog.c lib.dll.a -o prog4.exe
build -g -O2 prog.c lib.dll.a -o progopt.exe
build -g -O0 -fno-exceptions -fno-rtti cxx.cpp -o cxx.exe
build -g -O0 vars.c lib.dll.a -o vars.exe
build -g -O0 -fno-exceptions -fno-rtti vars.cpp -o varscxx.exe

build -g -O0 prog.c lib.dll.a -o progsplit.exe
llvm-objcopy --only-keep-debug progsplit.exe progsplit.dbg
llvm-objcopy --strip-debug progsplit.exe

# CodeView in PDB files beside the images, which name them without a directory. CodeView's paths are the compilation
# directory's, made /src, as is the linker's; the objects are compiled apart and named, so that no path of this
# computer but the SDK's own is in the PDB.
pdb() {
    out=$1
    shift
    "$bin/clang" --target=x86_64-pc-dos64 -ffreestanding -nostdlib -gcodeview -fdebug-compilation-dir=/src \
        -fcoverage-compilation-dir=/src -Xclang -object-file-name="$out.o" -c "$@" -o "$out.o"
    build "$out.o" lib.dll.a -o "$out.exe" -Wl,--pdb="$out.pdb" -Wl,-Xlink=-pdbaltpath:"$out.pdb" \
        -Wl,-Xlink=-pdbsourcepath:/src
    rm -f "$out.o"
}

pdb progpdb -O0 prog.c
pdb progpdbopt -O2 prog.c
pdb cxxpdb -O0 -fno-exceptions -fno-rtti cxx.cpp

# The C program again with an object of C++ without debugging information, as the C library's are: every object has
# a compiler's record in the PDB, which says C++ for it.
"$bin/clang" --target=x86_64-pc-dos64 -ffreestanding -nostdlib -c other.cpp -o other.o
"$bin/clang" --target=x86_64-pc-dos64 -ffreestanding -nostdlib -gcodeview -fdebug-compilation-dir=/src \
    -fcoverage-compilation-dir=/src -Xclang -object-file-name=progpdbmix.o -O0 -c prog.c -o progpdbmix.o
build progpdbmix.o other.o lib.dll.a -o progpdbmix.exe -Wl,--pdb=progpdbmix.pdb \
    -Wl,-Xlink=-pdbaltpath:progpdbmix.pdb -Wl,-Xlink=-pdbsourcepath:/src
rm -f other.o progpdbmix.o

rm -f lib.dll.a