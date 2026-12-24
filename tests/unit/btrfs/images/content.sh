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
# Writes the files the btrfs test images hold; btrfs_tests.cpp checks them:
#   hello.txt                  "Hello from btrfs!\n", modified 2001-02-03 04:05:06 UTC
#   readonly.txt               "Read only.\n", mode 0444
#   .hidden                    "Hidden.\n"
#   empty.txt                  nothing
#   Ñandú café.txt             "UTF-8 name.\n"
#   <255-byte name>.txt        "Long name.\n": "Long name " repeated, cut to 251 bytes, then ".txt"
#   text/lorem.txt             10000 lines "Line NNNNNN: the quick brown fox jumps over the lazy dog.\n", compressible
#   big.bin                    6 MiB, 32-bit word k (little endian) is k * 2654435761 mod 2^32, incompressible
#   sparse.bin                 1 MiB of holes but for the 4 KiB at 512 KiB, byte i of which is (i * 7) mod 251
#   huge.bin                   5 GiB of holes but for "Past 4 GiB.\n" at 4.5 GiB
#   deep/a/b/c/d/e/deep.txt    "Deep inside.\n"
#   many/fNNNN.txt             1000 files, NNNN from 0000, each "File NNNN.\n"
#   link                       a symbolic link to text/lorem.txt; abslink one to /hello.txt; dirlink one to deep/a
#
# Usage: source content.sh, then make_content <directory>.

make_content() {
    local content="$1"

    printf 'Hello from btrfs!\n' > "$content/hello.txt"
    touch -d '2001-02-03 04:05:06 UTC' "$content/hello.txt"
    printf 'Read only.\n' > "$content/readonly.txt"
    chmod 0444 "$content/readonly.txt"
    printf 'Hidden.\n' > "$content/.hidden"
    : > "$content/empty.txt"
    printf 'UTF-8 name.\n' > "$content/Ñandú café.txt"
    local long
    long="$(python3 -c 'print(("Long name " * 26)[:251] + ".txt")')"
    printf 'Long name.\n' > "$content/$long"

    mkdir -p "$content/text" "$content/deep/a/b/c/d/e" "$content/many"
    python3 -c '
import sys
for i in range(10000):
    sys.stdout.write("Line %06d: the quick brown fox jumps over the lazy dog.\n" % i)' > "$content/text/lorem.txt"
    python3 -c '
import struct, sys
sys.stdout.buffer.write(b"".join(struct.pack("<I", (k * 2654435761) % 2**32) for k in range(6 * 2**18)))' \
        > "$content/big.bin"
    python3 - "$content" << 'PY'
import os, sys
with open(os.path.join(sys.argv[1], "sparse.bin"), "wb") as f:
    f.seek(512 * 1024)
    f.write(bytes((i * 7) % 251 for i in range(4096)))
    f.truncate(1024 * 1024)
with open(os.path.join(sys.argv[1], "huge.bin"), "wb") as f:
    f.seek(9 * 2**29)
    f.write(b"Past 4 GiB.\n")
    f.truncate(5 * 2**30)
PY
    printf 'Deep inside.\n' > "$content/deep/a/b/c/d/e/deep.txt"

    for i in $(seq -f '%04g' 0 999); do
        printf 'File %s.\n' "$i" > "$content/many/f$i.txt"
    done

    ln -s text/lorem.txt "$content/link"
    ln -s /hello.txt "$content/abslink"
    ln -s deep/a "$content/dirlink"
}