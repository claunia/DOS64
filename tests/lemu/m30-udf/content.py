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
# The files of the m30-udf scenario's discs and disk, written into a directory: DATA, a tree of long names, a name
# outside ASCII, many entries, an empty file and a large one, and HASHES.MD5 beside it, the MD5 of each of DATA's files,
# which MD5DEEP on DOS64 checks copies against. Every file is dated 2026-12-24 12:00:00 UTC.
#
# Usage: content.py <directory>

import hashlib
import os
import sys

TIME = 1798113600  # 2026-12-24 12:00:00 UTC

def pattern(length, seed):
    """Bytes that tell where they are in a file: byte i is (i * seed + i / 251) mod 256."""
    return bytes((i * seed + i // 251) & 0xFF for i in range(length))

def files():
    """Each file of DATA: its path below it, with / between names, and its bytes."""
    text = b"".join(b"Line %04d of a file with a long name, read from UDF by DOS64.\r\n" % n for n in range(1, 61))
    yield "README.TXT", b"DOS64 UDF test volume.\r\n"
    yield "A long file name with spaces, as UDF keeps it.txt", text
    yield "\u00d1and\u00fa en espa\u00f1ol.txt", "Un \u00f1and\u00fa.\r\n".encode("utf-8")
    yield "EMPTY.TXT", b""
    yield "BIG.BIN", pattern(3 * 1024 * 1024 + 12345, 7)
    yield "Dir One/Dir Two/Deep file.txt", b"Three levels down.\r\n"
    for n in range(1, 4):
        yield "Photos from the summer/Holiday photo %03d.jpeg" % n, pattern(20000 + n * 1000, n + 2)
    for n in range(1, 201):
        yield "MANY/Entry number %04d of many.txt" % n, b"%d\r\n" % n

def main():
    root = sys.argv[1]
    lines = []

    for name, data in files():
        path = os.path.join(root, "DATA", *name.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        os.utime(path, (TIME, TIME))
        lines.append("%s  DATA\\%s\r\n" % (hashlib.md5(data).hexdigest(), name.replace("/", "\\")))

    with open(os.path.join(root, "HASHES.MD5"), "w", encoding="utf-8", newline="") as f:
        f.write("".join(lines))

    for directory, subdirectories, _ in os.walk(os.path.join(root, "DATA"), topdown=False):
        for name in subdirectories:
            os.utime(os.path.join(directory, name), (TIME, TIME))
    for path in (os.path.join(root, "HASHES.MD5"), os.path.join(root, "DATA")):
        os.utime(path, (TIME, TIME))

if __name__ == "__main__":
    main()