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
# Builds the filesystem test images with external tools, so the tests check DOS64 against what other systems write.
# The same files go on every image:
#   README.TXT                            "Hello from DOS64\r\n"
#   Long File Name.txt                    "A file with a long name.\r\n"
#   na<i diaeresis>ve caf<e acute>.txt    "Unicode name\r\n"
#   BIG.BIN                               300000 bytes, byte i is (i * 7) mod 251
#   DIR1\Nested Directory\deep.txt        "Deep inside.\r\n"
#   many\file number NNN.txt              150 files, NNN from 000, each holding its number
#
# Usage: make-images.sh <output directory>
# Needs mkfs.fat and mtools; prints "missing tools" and exits 0 without them, so the tests can be skipped. The ISO9660
# images also need xorriso, and are left out without it.

set -euo pipefail

out="$1"

for tool in mkfs.fat mcopy mmd; do
    if ! command -v "$tool" > /dev/null; then
        echo "missing tools"
        exit 0
    fi
done

mkdir -p "$out"

content="$(mktemp -d)"
trap 'rm -rf "$content"' EXIT

printf 'Hello from DOS64\r\n' > "$content/README.TXT"
printf 'A file with a long name.\r\n' > "$content/Long File Name.txt"
printf 'Unicode name\r\n' > "$content/naïve café.txt"
python3 -c 'import sys; sys.stdout.buffer.write(bytes((i * 7) % 251 for i in range(300000)))' > "$content/BIG.BIN"
mkdir -p "$content/DIR1/Nested Directory" "$content/many"
printf 'Deep inside.\r\n' > "$content/DIR1/Nested Directory/deep.txt"

for i in $(seq -f '%03g' 0 149); do
    printf '%s' "$i" > "$content/many/file number $i.txt"
done

make_image() {
    local image="$1" fat="$2" kib="$3" label="$4"

    rm -f "$image"
    mkfs.fat -C -F "$fat" -n "$label" -i 12345678 "$image" "$kib" > /dev/null 2>&1
    MTOOLS_SKIP_CHECK=1 mcopy -s -Q -i "$image" "$content"/* ::/
}

make_image "$out/fat12.img" 12 1440 "FLOPPY12"
make_image "$out/fat16.img" 16 32768 "DISK16"
make_image "$out/fat32.img" 32 65536 "DISK32"

if command -v xorriso > /dev/null; then
    # Level 1 names only: no Joliet, no Rock Ridge.
    rm -f "$out/plain.iso"
    xorriso -as mkisofs -quiet --norock -iso-level 1 -V DOS64CD -o "$out/plain.iso" "$content" > /dev/null 2>&1

    # Joliet long names alone, and Joliet with Rock Ridge. The Rock Ridge image also holds a path deeper than the
    # eight levels of ISO9660, which goes to a relocation directory.
    deep="$(mktemp -d)"
    mkdir -p "$deep/Level 1/2/3/4/5/6/7/8/9/10"
    printf 'At the bottom.\r\n' > "$deep/Level 1/2/3/4/5/6/7/8/9/10/bottom.txt"

    rm -f "$out/joliet.iso" "$out/rockridge.iso"
    xorriso -as mkisofs -quiet --norock -J -V DOS64CD -o "$out/joliet.iso" "$content" > /dev/null 2>&1
    xorriso -as mkisofs -quiet -J -R -rr_reloc_dir RR_MOVED -V DOS64CD -o "$out/rockridge.iso" -graft-points \
        "/=$content" "/Deep Tree=$deep" > /dev/null 2>&1
    rm -rf "$deep"
fi