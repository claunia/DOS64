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
# Generates DOS64's DBCSFONT.SYS, in the format lib/nls/include/nls/font.h describes for nls_font: the console's glyphs
# for the double-byte code pages 932, 936, 949 and 950, from the GNU Unifont glyphs in third_party/unifont:
#
#   tools/nls/gen_dbcs_font.py --unifont third_party/unifont --output DBCSFONT.SYS
#
# Each code page has 128 glyphs of 8x16 for its single bytes 0x80-0xFF and a table of 16x16 glyphs for the characters
# of its pairs, sorted by character. Code page 932 has a table of its own, with unifont_jp's Japanese forms; the others
# share one. Pairs whose Unifont glyph is 8 pixels wide (Greek, Cyrillic, some symbols) are centred in 16.

import argparse
import os
import struct

import codepages

MAGIC = b"DOS64FNT"
VERSION = 1
HEADER_SIZE = 16
ENTRY_SIZE = 16
BLANK_NARROW = bytes(16)

def read_hex(path):
    glyphs = {}

    with open(path, encoding="ascii") as source:
        for line in source:
            if line.strip():
                code, bitmap = line.strip().split(":")
                glyphs[int(code, 16)] = bytes.fromhex(bitmap)

    return glyphs

def wide(bitmap):
    """A glyph of 16x16, 2 bytes a line: 8x16 ones centred."""
    if len(bitmap) == 32:
        return bitmap

    out = b""

    for line in bitmap:
        value = line << 4
        out += bytes([value >> 8, value & 0xFF])

    return out

def narrow_glyphs(codepage, glyphs):
    out = b""

    for byte in range(0x80, 0x100):
        char = codepages.table(codepage).get(byte)
        bitmap = glyphs.get(ord(char)) if char else None
        out += bitmap if bitmap and len(bitmap) == 16 else BLANK_NARROW

    return out

def wide_table(characters, glyphs):
    found = sorted(code for code in characters if code in glyphs and code <= 0xFFFF)
    index = struct.pack("<%dH" % len(found), *found)
    index += bytes(-len(index) % 4)

    return struct.pack("<II", len(found), 0) + index + b"".join(wide(glyphs[code]) for code in found)

def main():
    parser = argparse.ArgumentParser(description="Generates DOS64's DBCSFONT.SYS.")
    parser.add_argument("--unifont", required=True)
    parser.add_argument("--output", required=True)
    arguments = parser.parse_args()

    unifont = read_hex(os.path.join(arguments.unifont, "unifont-dbcs.hex"))
    japanese = dict(unifont)
    japanese.update(read_hex(os.path.join(arguments.unifont, "unifont_jp-932.hex")))

    numbers = sorted(codepages.DOUBLE_BYTE)
    shared = set()

    for number in numbers:
        if number != 932:
            shared |= set(ord(char) for char in codepages.double_byte(number).values())

    tables = {
        "932": wide_table(set(ord(char) for char in codepages.double_byte(932).values()), japanese),
        "shared": wide_table(shared, unifont),
    }

    position = HEADER_SIZE + ENTRY_SIZE * len(numbers)
    body = b""
    table_offsets = {}

    for name, table in tables.items():
        table_offsets[name] = position + len(body)
        body += table

    entries = b""

    for number in numbers:
        glyphs = japanese if number == 932 else unifont
        narrow_offset = position + len(body)
        body += narrow_glyphs(number, glyphs)
        entries += struct.pack("<HHIII", number, 0, narrow_offset, table_offsets["932" if number == 932 else "shared"],
                               0)

    data = MAGIC + struct.pack("<HHI", VERSION, len(numbers), position + len(body)) + entries + body

    with open(arguments.output, "wb") as out:
        out.write(data)

if __name__ == "__main__":
    main()