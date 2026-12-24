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
# Makes the btrfs disk of the M30 btrfs scenario as Linux's tools make one: a GPT disk of two partitions of type Linux
# filesystem data, each formatted by mkfs.btrfs and filled from a directory (--rootdir):
#
#   partition 1  "LINUXROOT", compressed with Zstandard: the top level holds the subvolumes @, the default one, and
#                @home; @ holds the tree below, @home user/notes.txt ("Notes from home.\r\n") and user/Docs/todo.txt
#   partition 2  "LZODATA", compressed with LZO: the same tree, at its top level, its default subvolume
#
# The tree: README.TXT, "Long File Name.txt", "Ñandú café.txt", .profile (hidden), readonly.txt (read only),
# hello.txt (modified 2001-02-03 04:05:06 UTC), text/lorem.txt (580,000 bytes of text, which compresses well),
# data/random.bin (3 MiB that does not compress), deep/a/b/c/d/deep.txt, many/FILE000.TXT to FILE199.TXT, and link, a
# symbolic link to text/lorem.txt.
#
# It also writes, beside the disk, tree.md5: the MD5 of each file of the tree, as md5sum writes them, which MD5DEEP -k
# checks the files DOS64 reads and copies against; and copies the RAID 0 volume of the btrfs unit tests' images,
# raid0-1.img and raid0-2.img (two whole disks without a partition table), which a host-tests build made.
#
# Usage: mkbtrfs.sh <output directory> <directory of the unit tests' btrfs images>
# Needs mkfs.btrfs 6.3 or later, sfdisk and python3.

set -euo pipefail

out="$1"
images="$2"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

mkdir -p "$out"

tree() {
    local t="$1"

    mkdir -p "$t/text" "$t/data" "$t/deep/a/b/c/d" "$t/many"
    printf 'This disk was formatted btrfs by Linux.\r\n' > "$t/README.TXT"
    printf 'A long name.\r\n' > "$t/Long File Name.txt"
    printf 'UTF-8 name.\r\n' > "$t/Ñandú café.txt"
    printf 'PATH=/usr/bin\r\n' > "$t/.profile"
    printf 'Read only.\r\n' > "$t/readonly.txt"
    chmod 0444 "$t/readonly.txt"
    printf 'Hello from btrfs!\r\n' > "$t/hello.txt"
    touch -d '2001-02-03 04:05:06 UTC' "$t/hello.txt"
    python3 -c '
import sys
for i in range(10000):
    sys.stdout.write("Line %05d: the quick brown fox jumps over the lazy dog.\r\n" % i)' > "$t/text/lorem.txt"
    python3 -c '
import struct, sys
sys.stdout.buffer.write(b"".join(struct.pack("<I", (k * 2654435761) % 2**32) for k in range(3 * 2**18)))' \
        > "$t/data/random.bin"
    printf 'Deep inside.\r\n' > "$t/deep/a/b/c/d/deep.txt"

    for i in $(seq -f '%03g' 0 199); do
        printf 'File %s.\r\n' "$i" > "$t/many/FILE$i.TXT"
    done

    ln -s text/lorem.txt "$t/link"
}

# Partition 1: the subvolumes, the tree in @.
mkdir -p "$work/root/@" "$work/root/@home/user/Docs"
tree "$work/root/@"
printf 'Notes from home.\r\n' > "$work/root/@home/user/notes.txt"
printf 'Buy milk.\r\n' > "$work/root/@home/user/Docs/todo.txt"

# Partition 2: the tree at the top level.
mkdir -p "$work/data"
tree "$work/data"

part=$((300 * 1024 * 1024))

truncate -s "$part" "$work/p1.img" "$work/p2.img"
mkfs.btrfs -q -f -L LINUXROOT --compress zstd --rootdir "$work/root" --subvol default:@ --subvol rw:@home \
    "$work/p1.img" > /dev/null
mkfs.btrfs -q -f -L LZODATA --compress lzo --rootdir "$work/data" "$work/p2.img" > /dev/null

disk="$out/m30-btrfs-linux.img"
rm -f "$disk"
truncate -s $((part * 2 + 2 * 1024 * 1024)) "$disk"
sfdisk -q "$disk" << EOF
label: gpt
start=2048, size=$((part / 512)), type=0FC63DAF-8483-4772-8E79-3D69D8477DE4, name="root"
start=$((2048 + part / 512)), size=$((part / 512)), type=0FC63DAF-8483-4772-8E79-3D69D8477DE4, name="data"
EOF
dd if="$work/p1.img" of="$disk" bs=1M seek=1 conv=notrunc,sparse status=none
dd if="$work/p2.img" of="$disk" bs=1M seek=$((1 + part / 1048576)) conv=notrunc,sparse status=none

# The files' MD5s, the link's being its target's, as DOS64 reads it.
(cd "$work/data" && find . -type f -o -type l | sort | while read -r f; do md5sum < "$f" | sed "s|-\$|$f|"; done) \
    > "$out/tree.md5"

cp --sparse=always "$images/raid0-1.img" "$images/raid0-2.img" "$out/"