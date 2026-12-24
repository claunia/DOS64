#!/usr/bin/env python3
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
#
# Writes a disk of one partition holding a TESTFS volume, the format of tests/sdk/testfs's TESTFS.IFS, for the M30 IFS
# loading scenario: README.TXT, ALPHA.TXT, BETA.TXT and BRAVO.TXT, which takes three sectors, dated 2026-12-24 12:00.
#
#   mktestfs.py <image> [label]

import struct
import sys

SECTOR = 512
DISK_SECTORS = 4096       # 2 MiB.
PARTITION_START = 2048    # 1 MiB in, as partitioning tools leave it.
PARTITION_SECTORS = DISK_SECTORS - PARTITION_START

FILES = [
    ("README.TXT", b"A TESTFS volume, read by TESTFS.IFS.\r\n"),
    ("ALPHA.TXT", b"alpha\r\n"),
    ("BETA.TXT", b"beta\r\n"),
    ("BRAVO.TXT", b"".join(b"line %02d of BRAVO.TXT, which takes more than one sector\r\n" % n for n in range(1, 25))),
]

def volume(label):
    header = bytearray(SECTOR)
    header[0:8] = b"D64TSTFS"
    struct.pack_into("<III", header, 8, 1, len(FILES), 0x1234ABCD)
    header[20:20 + len(label)] = label.encode("ascii")

    entries = bytearray(SECTOR)
    data = bytearray()
    start = 2

    for i, (name, contents) in enumerate(FILES):
        entry = bytearray(32)
        entry[0:len(name)] = name.encode("ascii")
        entry[13] = 0x21  # Read-only and archive.
        struct.pack_into("<HBBBBB", entry, 14, 2026, 12, 24, 12, 0, 0)
        struct.pack_into("<II", entry, 24, len(contents), start)
        entries[i * 32:i * 32 + 32] = entry

        sectors = (len(contents) + SECTOR - 1) // SECTOR
        data += contents + bytes(sectors * SECTOR - len(contents))
        start += sectors

    return bytes(header + entries + data)

def main():
    if len(sys.argv) not in (2, 3):
        sys.exit("usage: mktestfs.py <image> [label]")

    label = sys.argv[2] if len(sys.argv) == 3 else "TESTFS VOL"

    disk = bytearray(DISK_SECTORS * SECTOR)

    # The MBR: one partition of type 06h, so that DOS64 gives it a drive letter as it does a FAT one.
    struct.pack_into("<B3sB3sII", disk, 446, 0, b"\xfe\xff\xff", 0x06, b"\xfe\xff\xff", PARTITION_START,
                     PARTITION_SECTORS)
    disk[510:512] = b"\x55\xaa"

    contents = volume(label[:31])
    disk[PARTITION_START * SECTOR:PARTITION_START * SECTOR + len(contents)] = contents

    with open(sys.argv[1], "wb") as f:
        f.write(disk)

main()