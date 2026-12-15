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
    # It also holds ZMULTI.BIN, 10000 bytes where byte i is (i * 11) mod 253, whose directory record is then split into
    # three extents of 4096, 4096 and 1808 bytes: xorriso only makes multi-extent files above 4 GiB.
    multi="$(mktemp)"
    python3 -c 'import sys; sys.stdout.buffer.write(bytes((i * 11) % 253 for i in range(10000)))' > "$multi"
    xorriso -as mkisofs -quiet --norock -iso-level 1 -V DOS64CD -o "$out/plain.iso" -graft-points "/=$content" \
        "/ZMULTI.BIN=$multi" > /dev/null 2>&1
    rm -f "$multi"
    python3 - "$out/plain.iso" << 'PY'
import struct, sys

with open(sys.argv[1], "r+b") as iso:
    iso.seek(16 * 2048 + 156 + 2)
    root = struct.unpack("<I", iso.read(4))[0]
    iso.seek(root * 2048)
    block = bytearray(iso.read(2048))

    at = 0
    while block[at] and block[at + 33:at + 33 + block[at + 32]] != b"ZMULTI.BIN;1":
        at += block[at]

    length = block[at]
    record = bytes(block[at:at + length])
    extent = struct.unpack("<I", record[2:6])[0]

    if not length or block[at + length] or at + 3 * length > 2048:
        sys.exit("plain.iso: cannot split ZMULTI.BIN")

    for part, size in enumerate((4096, 4096, 1808)):
        r = bytearray(record)
        r[2:10] = struct.pack("<I", extent + 2 * part) + struct.pack(">I", extent + 2 * part)
        r[10:18] = struct.pack("<I", size) + struct.pack(">I", size)
        r[25] |= 0x80 if part < 2 else 0
        block[at + part * length:at + (part + 1) * length] = r

    iso.seek(root * 2048)
    iso.write(block)
PY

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

    # El Torito: a BIOS image without emulation, then an EFI image (a FAT floppy) in a section of its own.
    boot="$(mktemp -d)"
    mkdir "$boot/boot"
    python3 -c 'import sys; sys.stdout.buffer.write(bytes(i % 256 for i in range(2048)))' > "$boot/boot/bios.bin"
    mkfs.fat -C -i 12345678 "$boot/boot/efi.img" 1440 > /dev/null 2>&1
    rm -f "$out/eltorito.iso"
    xorriso -as mkisofs -quiet --norock -V ELTORITO -b boot/bios.bin -no-emul-boot -boot-load-size 4 \
        -eltorito-alt-boot -e boot/efi.img -no-emul-boot -o "$out/eltorito.iso" "$boot" > /dev/null 2>&1
    rm -rf "$boot"
fi