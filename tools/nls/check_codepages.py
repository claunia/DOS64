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
# Checks the tables of codepages.FREEDOS against the CPIDOS fonts, which is how they were checked when they were
# imported (D051):
#
#   tools/nls/check_codepages.py [--art CODEPAGE:BYTE] third_party/cpidos/decompressed/*.CPI
#
# The code pages with published mappings (Python's codecs, ICU's, libiconv's) give each glyph of their fonts the
# characters it stands for. Each byte of a FreeDOS code page is then confirmed (its glyph is one of its character's),
# in conflict (its glyph is another character's, and the table gives it another: a homoglyph from another script, or
# a mistake), or unverified (no other code page has its glyph: look at it, --art draws it). Bytes that stand for a
# letter and its combining marks (D059) are counted apart: their glyphs were compared with their letters' by eye.
# Bytes 0x00-0x7F are ASCII.

import argparse
import collections
import struct
import sys
import unicodedata

import codepages

def read_cpi(path):
    """The 8x16 glyphs of each code page of a CPI file (FONT format)."""
    with open(path, "rb") as source:
        data = source.read()

    if data[:8] != b"\xffFONT   ":
        return {}

    position = struct.unpack_from("<I", data, 0x13)[0]
    count = struct.unpack_from("<H", data, position)[0]
    position += 2
    fonts = {}

    for _ in range(count):
        _, following, _, _, codepage, _, info = struct.unpack_from("<HIH8sH6sI", data, position)
        _, font_count, _ = struct.unpack_from("<HHH", data, info)
        font = info + 6

        for _ in range(font_count):
            height, _, _, _, glyphs = struct.unpack_from("<BBBBH", data, font)
            font += 6

            if height == 16:
                fonts.setdefault(codepage, [data[font + i * 16:font + i * 16 + 16] for i in range(glyphs)])

            font += glyphs * height

        position = following

    return fonts

def name(char):
    return "U+%04X %s" % (ord(char), unicodedata.name(char, "?"))

def main():
    parser = argparse.ArgumentParser(description="Checks FreeDOS's code pages against the CPIDOS fonts.")
    parser.add_argument("--art", action="append", default=[], help="draws the glyph of CODEPAGE:BYTE (hexadecimal)")
    parser.add_argument("fonts", nargs="+")
    arguments = parser.parse_args()

    fonts = {}

    for path in arguments.fonts:
        for codepage, glyphs in read_cpi(path).items():
            fonts.setdefault(codepage, glyphs)

    for item in arguments.art:
        codepage, byte = item.split(":")
        text = codepages.decode_text(int(byte, 16), int(codepage))
        print("%s:%s %s" % (codepage, byte, ", ".join(name(char) for char in text) if text else "undefined"))

        for row in fonts[int(codepage)][int(byte, 16)]:
            print("".join("#" if row & (0x80 >> bit) else "." for bit in range(8)))

    if arguments.art:
        return

    known = collections.defaultdict(collections.Counter)

    for codepage in codepages.SINGLE_BYTE:
        if codepage in fonts and codepage not in codepages.FREEDOS:
            for byte in range(0x80, 0x100):
                char = codepages.decode(byte, codepage)

                if char:
                    known[fonts[codepage][byte]][char] += 1

    for codepage in codepages.FREEDOS:
        if codepage not in fonts:
            print("%d: no font" % codepage)
            continue

        counts = collections.Counter()

        for byte in range(0x80, 0x100):
            char = codepages.decode(byte, codepage)
            others = known.get(fonts[codepage][byte])

            if not char and codepages.decode_text(byte, codepage):
                counts["sequence"] += 1
            elif not char:
                counts["undefined"] += 1
            elif not others:
                counts["unverified"] += 1
            elif char in others:
                counts["confirmed"] += 1
            else:
                counts["conflict"] += 1
                print("%d:%02X %s; the glyph is %s" % (codepage, byte, name(char),
                                                     ", ".join(name(other) for other in others)))

        print("%d: %s" % (codepage, ", ".join("%d %s" % (counts[kind], kind) for kind in
                                               ("confirmed", "conflict", "unverified", "sequence",
                                                                     "undefined"))))

if __name__ == "__main__":
    main()