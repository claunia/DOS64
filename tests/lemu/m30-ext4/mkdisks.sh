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
# Makes the M30 ext4 scenario's three disks with Linux's mke2fs and debugfs, partitioned as Linux partitions them:
#
#   m30-ext2.img  MBR, one partition of type 83h, ext2, label LINUX2
#   m30-ext3.img  GPT, one Linux file system data partition, ext3, label LINUX3, its journal dirty: JOURNAL.TXT's last
#                 contents are only in the journal, as on a disk unplugged before Linux wrote them back
#   m30-ext4.img  MBR, one partition of type 83h, ext4 with today's features and inline data, label LINUX4
#
# Each holds the same tree (see README.md). Usage: mkdisks.sh <output directory>

set -euo pipefail

out="${1:?usage: mkdisks.sh <output directory>}"
export MKE2FS_CONFIG=/nonexistent/mke2fs.conf
export E2FSPROGS_FAKE_TIME=1766577600  # 2025-12-24 12:00 UTC

work="$(mktemp -d)"
trap 'rm -rf "${work:?}"' EXIT

tree="$work/tree"
mkdir -p "$tree/Linux Notes" "$tree/src/lib/deep" "$tree/src/docs"
printf 'This file has a name longer than DOS ever allowed.\nIt was written on Linux.\n' \
    > "$tree/Linux Notes/A long file name from Linux.txt"
printf 'upper case\n' > "$tree/Linux Notes/README"
printf 'lower case\n' > "$tree/Linux Notes/readme"
printf 'export PS1=linux\n' > "$tree/.bashrc"
printf '#include <stdio.h>\n\nint main(void)\n{\n    puts("Hello from ext4");\n    return 0;\n}\n' > "$tree/src/main.c"
printf 'int add(int a, int b) { return a + b; }\n' > "$tree/src/lib/util.c"
printf 'Read the source in src.\n' > "$tree/src/docs/Read Me First.txt"
python3 -I -c 'import sys; sys.stdout.buffer.write(bytes((i * 7 + i // 251) % 256 for i in range(200000)))' \
    > "$tree/src/lib/deep/data.bin"
python3 -I -c 'import sys; sys.stdout.buffer.write(bytes((i * 13) % 251 for i in range(1 << 20)))' > "$tree/big.bin"
python3 -I -c 'import sys; sys.stdout.write("before " * 10)' > "$tree/journal.txt"
ln -s "Linux Notes/A long file name from Linux.txt" "$tree/notes-link.txt"
touch -d '2024-06-07 08:09:10 UTC' "$tree/src/main.c"

# disk <image> <MiB> <mbr|gpt> <file system image>: the file system at 1 MiB in a partition of the disk's rest.
disk() {
    local image="$1" mib="$2" scheme="$3" fs="$4"

    rm -f "$image"
    truncate -s "${mib}M" "$image"
    dd if="$fs" of="$image" bs=1M seek=1 conv=notrunc status=none
    python3 -I - "$image" "$scheme" << 'PY'
import struct, sys, uuid, zlib

image, scheme = sys.argv[1], sys.argv[2]
with open(image, "r+b") as f:
    f.seek(0, 2)
    sectors = f.tell() // 512
    first, last = 2048, sectors - 34 if scheme == "gpt" else sectors - 1
    mbr = bytearray(512)
    if scheme == "mbr":
        struct.pack_into("<I", mbr, 440, 0x64736F64)
        mbr[446:462] = struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", 0x83, b"\xfe\xff\xff", first, last - first + 1)
    else:
        # The protective MBR, then the GPT: one Linux file system data partition.
        protective = min(sectors - 1, 0xFFFFFFFF)
        mbr[446:462] = struct.pack("<B3sB3sII", 0, b"\x00\x02\x00", 0xEE, b"\xfe\xff\xff", 1, protective)
        linux = uuid.UUID("0FC63DAF-8483-4772-8E79-3D69D8477DE4").bytes_le
        entry = linux + uuid.UUID("6d0e2d3a-1f1e-4a8b-9c2d-5f4e3d2c1b0a").bytes_le + struct.pack("<QQQ", first, last, 0)
        entry += "Linux".encode("utf-16-le").ljust(72, b"\0")
        entries = entry.ljust(128 * 128, b"\0")
        crc = zlib.crc32(entries)
        def header(current, backup, table):
            h = bytearray(struct.pack("<8sIIIIQQQQ16sQIII", b"EFI PART", 0x10000, 92, 0, 0, current, backup, 34,
                                      sectors - 34, uuid.UUID("1a2b3c4d-5e6f-4a8b-9c0d-1e2f3a4b5c6d").bytes_le, table,
                                      128, 128, crc))
            struct.pack_into("<I", h, 16, zlib.crc32(h))
            return bytes(h).ljust(512, b"\0")
        f.seek(512)
        f.write(header(1, sectors - 1, 2) + entries)
        f.seek((sectors - 33) * 512)
        f.write(entries + header(sectors - 1, 1, sectors - 33))
    mbr[510:512] = b"\x55\xaa"
    f.seek(0)
    f.write(mbr)
PY
}

mke2fs -q -F -t ext2 -L LINUX2 -d "$tree" "$work/ext2.fs" 31M
disk "$out/m30-ext2.img" 32 mbr "$work/ext2.fs"

mke2fs -q -F -t ext4 -b 4096 -I 512 -O inline_data,metadata_csum_seed,orphan_file -L LINUX4 -d "$tree" \
    "$work/ext4.fs" 47M
disk "$out/m30-ext4.img" 48 mbr "$work/ext4.fs"

# ext3, whose journal holds a committed transaction never written back: journal.txt's block, now "after! " ten times,
# and its inode, now 70 bytes long.
mke2fs -q -F -t ext3 -b 4096 -L LINUX3 -d "$tree" "$work/ext3.fs" 31M
data="$(debugfs -R "bmap journal.txt 0" "$work/ext3.fs" 2> /dev/null)"
read -r iblock ioffset < <(debugfs -R "imap journal.txt" "$work/ext3.fs" 2> /dev/null |
                           sed -n 's/.*located at block \([0-9]*\), offset \(0x[0-9a-f]*\).*/\1 \2/p')
python3 -I - "$work/ext3.fs" "$iblock" "$ioffset" "$work" << 'PY'
import struct, sys

image, iblock, ioffset, work = sys.argv[1], int(sys.argv[2]), int(sys.argv[3], 16), sys.argv[4]
with open(image, "rb") as f:
    f.seek(iblock * 4096)
    table = bytearray(f.read(4096))
struct.pack_into("<I", table, ioffset + 4, 70)
open(work + "/journal.blk", "wb").write((b"after! " * 10).ljust(4096, b"\0") + table)
PY
debugfs -w -f - "$work/ext3.fs" > /dev/null 2>&1 << DEBUGFS
jo
jw -b $data,$iblock $work/journal.blk
jc
DEBUGFS
disk "$out/m30-ext3.img" 32 gpt "$work/ext3.fs"

for image in m30-ext2 m30-ext3 m30-ext4; do
    echo "$out/$image.img"
done