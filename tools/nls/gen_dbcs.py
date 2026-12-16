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
# Generates DOS64's DBCS.SYS, in the format lib/nls/include/nls/codepage.h describes for nls_dbcs: the characters of
# two bytes of the double-byte code pages 932 (Japanese), 936 (Simplified Chinese), 949 (Korean) and 950 (Traditional
# Chinese), from Python's codecs (cp932, gbk, cp949 and cp950), which follow the mappings Microsoft published through
# Unicode:
#
#   tools/nls/gen_dbcs.py --output DBCS.SYS

import argparse
import struct

import codepages

MAGIC = b"DOS64DBC"
VERSION = 1
HEADER_SIZE = 16
ENTRY_SIZE = 24

def tables(number):
    codec, ranges = codepages.DOUBLE_BYTE[number]
    pairs = codepages.double_byte(number)
    lead_first = min(low for low, high in ranges)
    lead_last = max(high for low, high in ranges)
    trail_first = min(code & 0xFF for code in pairs)
    trail_last = max(code & 0xFF for code in pairs)
    to_unicode = []

    for lead in range(lead_first, lead_last + 1):
        for trail in range(trail_first, trail_last + 1):
            char = pairs.get(lead << 8 | trail)
            to_unicode.append(ord(char) if char else 0xFFFD)

    # From Unicode, each character goes to the pair the codec itself gives it, where several pairs have it.
    from_unicode = {}

    for code, char in sorted(pairs.items()):
        if char in from_unicode or ord(char) > 0xFFFF:
            continue
        encoded = char.encode(codec)
        from_unicode[char] = encoded[0] << 8 | encoded[1] if len(encoded) == 2 else code

    reverse = sorted((ord(char), code) for char, code in from_unicode.items())

    return (lead_first, lead_last, trail_first, trail_last, struct.pack("<%dH" % len(to_unicode), *to_unicode),
            b"".join(struct.pack("<HH", char, code) for char, code in reverse), len(reverse))

def main():
    parser = argparse.ArgumentParser(description="Generates DOS64's DBCS.SYS.")
    parser.add_argument("--output", required=True)
    arguments = parser.parse_args()

    numbers = sorted(codepages.DOUBLE_BYTE)
    built = [tables(number) for number in numbers]
    position = HEADER_SIZE + ENTRY_SIZE * len(numbers)
    entries = b""
    body = b""

    for number, tables_of in zip(numbers, built):
        lead_first, lead_last, trail_first, trail_last, to_unicode, from_unicode, count = tables_of
        to_offset = position + len(body)
        body += to_unicode + bytes(-len(to_unicode) % 4)
        from_offset = position + len(body)
        body += from_unicode
        entries += struct.pack("<HBBBBHIIII", number, lead_first, lead_last, trail_first, trail_last, 0, to_offset,
                               from_offset, count, 0)

    data = MAGIC + struct.pack("<HHI", VERSION, len(numbers), position + len(body)) + entries + body

    with open(arguments.output, "wb") as out:
        out.write(data)

if __name__ == "__main__":
    main()