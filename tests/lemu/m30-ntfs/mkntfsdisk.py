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
# Makes the disk of the M30 NTFS scenario: two NTFS partitions on an MBR disk, and the hashes MD5DEEP checks their
# files with on DOS64.
#
# - Partition 1 (type 07h, 16 MiB) is the NTFS reader's test image, tests/unit/ntfs/images/ntfs.img.xz, which mkntfs
#   formatted and libntfs-3g and wimlib filled: long and Unicode names, a short name Windows' way, files compressed by
#   NTFS and Windows' compact files of every format, sparse and fragmented files, 600 files in one directory. ntfsref.c
#   writes the same files to a directory, from content.h, for their hashes.
# - Partition 2 (type 07h, 64 MiB), label "DOS64 TREE", is formatted by mkntfs and filled through ntfs-3g, mounted
#   with FUSE: a tree of directories with long names, Windows' short names given to some of them, as Windows gives
#   them, one that DOS64 would not make (LETTER~2.TXT), a directory whose files NTFS compresses, and a file of 3 MiB.
#
# Writes <disk>, and KNOWN1.TXT and KNOWN2.TXT beside it: hashdeep's MD5 hashes of each partition's files, with paths
# relative to its root, but for partition 1's hidden MixedCase.Txt.
#
# Usage: mkntfsdisk.py <disk>
# Needs mkntfs (MKNTFS, else from PATH), ntfs-3g and fusermount, setfattr, hashdeep and a C compiler (CC, else cc).

import hashlib
import lzma
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
MIB = 1024 * 1024
SECTOR = 512
P1_START, P1_SIZE = 1 * MIB, 16 * MIB
P2_START, P2_SIZE = 18 * MIB, 64 * MIB
DISK_SIZE = 83 * MIB

def data(seed, size, text=False):
    """Bytes of a file, the same on every run: lines of text that NTFS compresses, or bytes from SHA-256."""
    if text:
        out = bytearray()
        line = 0
        while len(out) < size:
            out += ("%s line %06d: the quick brown fox jumps over the lazy dog.\r\n" % (seed, line)).encode()
            line += 1
        return bytes(out[:size])
    out = bytearray()
    counter = 0
    while len(out) < size:
        out += hashlib.sha256(("%s/%d" % (seed, counter)).encode()).digest()
        counter += 1
    return bytes(out[:size])

# Partition 2's tree: path, size, text or not.
TREE = [
    ("Program Files/DOS64 Test Suite/Read Me First.txt", 2500, True),
    ("Program Files/DOS64 Test Suite/LICENSE.TXT", 1200, True),
    ("Documents and Settings/A User/My Documents/Letter to the editor.txt", 4321, True),
    ("Documents and Settings/A User/My Documents/Budget 2026.csv", 777, True),
    ("Large/A big file of three megabytes.bin", 3 * MIB, False),
    ("UPPER.TXT", 100, True),
    ("lower.txt", 200, True),
    ("Mixed.Case.Name.txt", 300, True),
    ("Caf\u00e9 cr\u00e8me \u00f1and\u00fa.txt", 400, True),
    ("Empty file.txt", 0, True),
] + [("Program Files/DOS64 Test Suite/bin/tool number %d.dat" % i, 1000 * i + 17, False) for i in range(1, 11)] \
  + [("Documents and Settings/A User/My Documents/Photos 2026/photo %03d.raw" % i, 20000 + i * 37, False)
     for i in range(30)] \
  + [("Compressed Logs/log-2026-12-%02d.txt" % d, 50000 + d * 101, True) for d in range(1, 21)]

# The short names Windows would have given, put on the volume as Windows puts them.
DOS_NAMES = [
    ("Program Files", "PROGRA~1"),
    ("Documents and Settings", "DOCUME~1"),
    ("Program Files/DOS64 Test Suite", "DOS64T~1"),
    ("Program Files/DOS64 Test Suite/Read Me First.txt", "README~1.TXT"),
    ("Documents and Settings/A User/My Documents/Letter to the editor.txt", "LETTER~2.TXT"),
]

def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)

def make_tree(directory):
    for path, size, text in TREE:
        full = os.path.join(directory, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "wb") as f:
            f.write(data(path, size, text))

def known(directory, output):
    """hashdeep's MD5s of every file, with paths relative to @p directory."""
    names = sorted(os.listdir(directory))
    result = subprocess.run(["hashdeep", "-c", "md5", "-r", "-l"] + names, cwd=directory, check=True,
                            capture_output=True)
    with open(output, "wb") as f:
        f.write(result.stdout)

def partition_entry(start, size):
    # Not bootable, CHS past 8 GB (the LBA fields count), type 07h.
    return struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", 0x07, b"\xfe\xff\xff", start // SECTOR, size // SECTOR)

def main():
    if len(sys.argv) != 2:
        sys.exit("usage: mkntfsdisk.py <disk>")
    disk = os.path.abspath(sys.argv[1])
    out = os.path.dirname(disk)
    mkntfs = os.environ.get("MKNTFS", "mkntfs")
    work = tempfile.mkdtemp(prefix="mkntfsdisk-", dir=out)
    try:
        # Partition 1: the reader's test image, and its files from content.h.
        with lzma.open(os.path.join(ROOT, "tests/unit/ntfs/images/ntfs.img.xz")) as f:
            part1 = f.read()
        assert len(part1) == P1_SIZE
        tool = os.path.join(work, "ntfsref")
        run(os.environ.get("CC", "cc"), "-O1", "-o", tool, os.path.join(HERE, "ntfsref.c"),
            "-I" + os.path.join(ROOT, "tests/unit/ntfs/images"))
        run(tool, os.path.join(work, "ref1"))
        # MixedCase.Txt is hidden and system on the volume, which MD5DEEP and XCOPY pass over, as DOS's do.
        os.remove(os.path.join(work, "ref1", "MixedCase.Txt"))
        known(os.path.join(work, "ref1"), os.path.join(out, "KNOWN1.TXT"))

        # Partition 2: formatted by mkntfs, filled through ntfs-3g.
        part2 = os.path.join(work, "part2.img")
        with open(part2, "wb") as f:
            f.truncate(P2_SIZE)
        run(mkntfs, "-q", "-F", "-f", "-s", "512", "-c", "4096", "-p", str(P2_START // SECTOR), "-H", "255", "-S",
            "63", "-L", "DOS64 TREE", part2)
        tree = os.path.join(work, "ref2")
        make_tree(tree)
        known(tree, os.path.join(out, "KNOWN2.TXT"))
        mount = os.path.join(work, "mnt")
        os.mkdir(mount)
        run("ntfs-3g", "-o", "compression,no_def_opts,uid=%d,gid=%d" % (os.getuid(), os.getgid()), part2, mount)
        try:
            # The compressed directory is marked first, so that the files made in it are compressed.
            os.mkdir(os.path.join(mount, "Compressed Logs"))
            run("setfattr", "-n", "system.ntfs_attrib_be", "-v", "0x00000810", os.path.join(mount, "Compressed Logs"))
            # Only the data: ntfs-3g keeps no Unix modes or times to copy.
            for path, _, _ in TREE:
                target = os.path.join(mount, path)
                os.makedirs(os.path.dirname(target), exist_ok=True)
                shutil.copyfile(os.path.join(tree, path), target)
            for path, dos_name in DOS_NAMES:
                run("setfattr", "-n", "system.ntfs_dos_name", "-v", dos_name, os.path.join(mount, path))
        finally:
            run("fusermount", "-u", mount)

        # The disk: an MBR with the two partitions.
        mbr = bytearray(SECTOR)
        mbr[440:444] = struct.pack("<I", 0x4E544653)
        mbr[446:462] = partition_entry(P1_START, P1_SIZE)
        mbr[462:478] = partition_entry(P2_START, P2_SIZE)
        mbr[510:512] = b"\x55\xaa"
        with open(disk, "wb") as f:
            f.truncate(DISK_SIZE)
            f.write(mbr)
            f.seek(P1_START)
            f.write(part1)
            f.seek(P2_START)
            with open(part2, "rb") as p:
                shutil.copyfileobj(p, f)
    finally:
        shutil.rmtree(work)

if __name__ == "__main__":
    main()