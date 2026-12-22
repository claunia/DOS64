#!/usr/bin/env bash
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
# Builds the DPMI test matrix's disk, build/<preset>/lemu/m13-matrix.img (64 MiB, one FAT16 partition, label MATRIX),
# from freely licensed DOS programs built with each DOS extender, as FreeDOS packages them. The packages are
# downloaded once into build/<preset>/lemu/m13-cache and checked against the SHA-256 sums below; a package that cannot
# be downloaded or whose sum differs is skipped and named. The programs go in \BIN, a subset of Open Watcom (the
# DOS/4GW compiler, linker, headers and DOS libraries) in \WATCOM, and the scenario's small input files in \TEST. The
# disk stays in the build directory: the programs are never committed or put on DOS64's images. Needs curl,
# sha256sum, unzip, sfdisk and mtools.
#
# Borland's PowerPack is not freely distributable, so its test needs the tester's own copy of Borland C++: when
# BORLAND names a directory, made as tests/lemu/m13-dpmi/README.md says, it is copied to \BORLAND on the disk.
#
# Usage: [BORLAND=<directory>] tests/lemu/m13-dpmi/make-matrix.sh [preset]

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
out="$root/build/${1:-uefi-debug}/lemu"
cache="$out/m13-cache"
disk="$out/m13-matrix.img"
repository="https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/latest"

# Package, its SHA-256 sum, and the programs taken from it (paths in the package, any case).
packages=(
    "devel/nasm f3497ec94f76b508a74904926a479cf33d75f6da332c432dfa72d5aaa2903cbe DEVEL/NASM/NASM.EXE"
    "archiver/unzip 6a5bb01878beec53a34f9c783498008ce0a09638bb4da84f800196fcaca6e0a8 BIN/UNZIP.EXE"
    "archiver/zip 264a895e2fe7dd428d99f743df3e4744ba17ef2baadabcd3087e0e9556450e8a BIN/ZIP.EXE"
    "archiver/gzip 1684f847a4ae5f011028df614ca2004dd09eca4f4a76336dd2332aec9366f91e BIN/GZIP386.EXE"
    "devel/fasm 27f347a47e9690ac8e30cec31414c1b34cf06611b0ca66865dbbc1e9c99c73e4 DEVEL/FASM/FASM.EXE"
    "devel/jwasm 360e643460c4adbf73e94d48f6ec92a48f11f9edff6ef4f69fe97809e81641b8 DEVEL/JWASM/JWASMD.EXE"
    "archiver/7zip 5e8085d930be7d70c7515a81f6f716e02a8d949d11aafc33d698817ab37aaabe BIN/7ZA.EXE BIN/7ZDEC.EXE"
    "devel/euphoria a3d1085c2eba81f7070dc528a66e2178e68b1578a78209765a38f25d7e5b0f7d DEVEL/EUPHORIA/BIN/EX.EXE"
    "devel/lua ff640089921398182ee9b92aefa97662f90c279f8476234360643990e32361d5 DEVEL/LUA/BIN/LUA.EXE"
    "util/dos32a 7ca1d147dbb0bd64346b93788c7f524311d7848b010fba8f5f69dce2b845a396 BIN/SB.EXE"
    "devel/regina bb56d5dcaba028b5ba7da68dc2b0663020181d54ede10a43b716ee75140252fb DEVEL/REGINA/REXX.EXE"
    "devel/watcomc 2a623ac852a84f5bbf6a1cf73666354805b326a72337f942df30c918de81d3d3 DEVEL/WATCOMC/BINW/DOS4GW.EXE"
)

mkdir -p "$cache"
rm -f "$disk"
truncate -s 64M "$disk"
echo 'start=2048, type=6' | sfdisk -q "$disk"
mformat -i "$disk@@1M" -T 129024 -h 16 -s 63 -v MATRIX ::
mmd -i "$disk@@1M" ::/BIN ::/TEST

# Copies the file of the extracted package @p 1 at path @p 2, found whatever its case, to @p 3 on the disk.
put()
{
    local file
    file="$(find "$1" -ipath "$1/$2" -type f -print -quit)"

    if [ -z "$file" ]; then
        echo "missing: $2"
        return 1
    fi

    mcopy -o -i "$disk@@1M" "$file" "::/$3"
}

for entry in "${packages[@]}"; do
    read -r package sum programs <<<"$entry"
    name="$(basename "$package")"
    zip="$cache/$name.zip"

    if [ ! -f "$zip" ] && ! curl -sfL "$repository/$package.zip" -o "$zip"; then
        rm -f "$zip"
        echo "skipped: $name (cannot be downloaded)"
        continue
    fi

    if [ "$(sha256sum "$zip" | cut -d' ' -f1)" != "$sum" ]; then
        echo "skipped: $name (its SHA-256 sum is not the one expected; remove $zip to download it again)"
        continue
    fi

    rm -rf "$cache/$name"
    unzip -qo "$zip" -d "$cache/$name"

    for program in $programs; do
        put "$cache/$name" "$program" "BIN/$(basename "${program^^}")" || true
    done

    echo "copied: $name"
done

# Open Watcom's 32-bit DOS compiler, linker, headers and libraries, for a program built and run under DOS/4GW.
watcom="$cache/watcomc/DEVEL/WATCOMC"

if [ -d "$watcom" ]; then
    mmd -i "$disk@@1M" ::/WATCOM ::/WATCOM/BINW ::/WATCOM/H ::/WATCOM/H/SYS ::/WATCOM/LIB386 ::/WATCOM/LIB386/DOS

    for file in BINW/WCL386.EXE BINW/WCC386.EXE BINW/WLINK.EXE BINW/DOS4GW.EXE BINW/WSTUB.EXE BINW/WLINK.LNK \
                BINW/WLSYSTEM.LNK LICENSE.TXT; do
        put "$watcom" "$file" "WATCOM/$file"
    done

    find "$watcom/H" -maxdepth 1 -type f -exec mcopy -o -i "$disk@@1M" {} ::/WATCOM/H/ \;
    find "$watcom/H/SYS" -maxdepth 1 -type f -exec mcopy -o -i "$disk@@1M" {} ::/WATCOM/H/SYS/ \;
    find "$watcom/LIB386" -maxdepth 1 -type f -exec mcopy -o -i "$disk@@1M" {} ::/WATCOM/LIB386/ \;
    find "$watcom/LIB386/DOS" -maxdepth 1 -type f -exec mcopy -o -i "$disk@@1M" {} ::/WATCOM/LIB386/DOS/ \;
fi

# The tester's own Borland C++ files, for the PowerPack's test.
if [ -n "${BORLAND:-}" ]; then
    mcopy -s -o -i "$disk@@1M" "$BORLAND" ::/BORLAND
    mattrib -/ -r -i "$disk@@1M" ::/BORLAND
    echo "copied: $BORLAND"
fi

# The scenario's inputs, with DOS line endings.
input()
{
    printf '%s\r\n' "${@:2}" >"$cache/$1"
    mcopy -o -i "$disk@@1M" "$cache/$1" "::/TEST/$1"
}

input T.ASM 'org 100h' 'mov ah,9' 'mov dx,m' 'int 21h' 'ret' 'm db "assembled$"'
input HELLO.C '#include <stdio.h>' 'int main(void)' '{' '    printf("DOS/4GW %d\n", 6 * 7);' '    return 0;' '}'
input T.REX 'say "REXX" 2+3'
input T.LUA 'print("Lua", 6*7)'
input T.EX 'puts(1, "Euphoria\n")'
input J.ASM '.model tiny' '.code' 'org 100h' 'start:' 'mov dx, offset m' 'mov ah, 9' 'int 21h' 'mov ax, 4C00h' \
    'int 21h' 'm db "JWasm assembled$"' 'end start'
input H.TXT 'hello matrix'
input WATCOM.BAT '@ECHO OFF' 'SET WATCOM=D:\WATCOM' 'SET INCLUDE=D:\WATCOM\H' 'SET PATH=D:\WATCOM\BINW;%PATH%'

echo "$disk"