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
# Generates lib/nls/src/macencodings.c: the Macintosh encodings AFP 2's servers spell names in, from Apple's mappings
# in third_party/codepages/apple, and the one nearest each DOS code page (D398).
#
# Each encoding gets the Unicode character of each of its single bytes. Mac Japanese, Chinese and Korean, which have
# pairs of bytes too, keep their pairs as the differences from the DOS code page they are nearest (932, 936, 950 and
# 949), whose pairs DBCS.SYS holds and the system has whenever that code page is active: the ranges of lead and trail
# bytes the encoding uses, the pairs of the code page the encoding lacks, as ranges, and the pairs it gives another
# character, or gives where the code page has none. That keeps AFP.IFS a few kilobytes larger instead of a few hundred.
#
# Text converts back to the bytes it came from: where Apple maps several bytes to one character (Mac Hebrew's and
# Mac Arabic's right-to-left copies of ASCII's punctuation, marked <RL>), the first byte keeps it and the others are
# left undefined, and bytes Apple maps to a sequence of characters (Apple's own additions, with private-use variant
# tags) are undefined. Names holding them are shown by their aliases. The generator checks the conversions the C code
# makes against Apple's mappings, byte by byte and pair by pair. Run it again after changing the mappings:
#
#   tools/nls/gen_macencodings.py > lib/nls/src/macencodings.c

import os
import re

import codepages

HERE = os.path.dirname(os.path.abspath(__file__))
APPLE = os.path.join(HERE, "..", "..", "third_party", "codepages", "apple")
header = open(os.path.join(HERE, "..", "..", "lib", "nls", "include", "nls", "codepage.h")).read()
license_block = header.split("/**\n * @file")[0]

# Each encoding: its Mac OS text encoding number (the TextEncoding base, which AFP 3's names carry as their hint), its
# name, Apple's file, and the DOS code page whose pairs it shares (double-byte encodings only).
ENCODINGS = [
    (0, "Mac Roman", "ROMAN.TXT", 0),
    (1, "Mac Japanese", "JAPANESE.TXT", 932),
    (2, "Mac Chinese Traditional", "CHINTRAD.TXT", 950),
    (3, "Mac Korean", "KOREAN.TXT", 949),
    (4, "Mac Arabic", "ARABIC.TXT", 0),
    (5, "Mac Hebrew", "HEBREW.TXT", 0),
    (6, "Mac Greek", "GREEK.TXT", 0),
    (7, "Mac Cyrillic", "CYRILLIC.TXT", 0),
    (25, "Mac Chinese Simplified", "CHINSIMP.TXT", 936),
    (29, "Mac Central European", "CENTEURO.TXT", 0),
    (35, "Mac Turkish", "TURKISH.TXT", 0),
    (37, "Mac Icelandic", "ICELAND.TXT", 0),
]

# The Macintosh encoding nearest each DOS code page that is not Mac Roman's: by its script, as the roadmap lists them.
NEAREST = {
    775: 29, 852: 29,                                                         # Baltic and Central European
    808: 7, 848: 7, 849: 7, 855: 7, 866: 7, 872: 7, 1125: 7, 1131: 7,          # Cyrillic
    737: 6, 851: 6, 869: 6,                                                   # Greek
    857: 35,                                                                  # Turkish
    861: 37,                                                                  # Icelandic
    856: 5, 862: 5,                                                           # Hebrew
    864: 4,                                                                   # Arabic
    932: 1, 936: 25, 949: 3, 950: 2,                                          # the double-byte ones
}

def read_apple(name):
    """Apple's mapping: each code, and its character, or None for a sequence."""
    mapping = {}
    for line in open(os.path.join(APPLE, name), encoding="ascii"):
        line = line.split("#")[0].strip()
        if not line:
            continue
        code, target = line.split()[:2]
        # A direction hint (<LR>, <RL>) before a single character keeps the character.
        target = re.sub(r"^<[A-Z]+>\+", "", target)
        parts = target.split("+")
        mapping[int(code, 16)] = chr(int(parts[0], 16)) if len(parts) == 1 else None
    return mapping

def canonical(mapping):
    """The codes that convert back to themselves: the first of each character's codes."""
    result, seen = {}, set()
    for code in sorted(mapping):
        char = mapping[code]
        if char is None or char in seen:
            continue
        seen.add(char)
        result[code] = char
    return result

def ranges(values):
    """Sorted values as ranges of consecutive ones."""
    out = []
    for value in sorted(values):
        if out and out[-1][1] + 1 == value:
            out[-1][1] = value
        else:
            out.append([value, value])
    return out

def dos_from_unicode(number):
    """Each character's pair in a DOS code page, as DBCS.SYS gives it (tools/nls/gen_dbcs.py)."""
    codec = codepages.DOUBLE_BYTE[number][0]
    result = {}
    for code, char in sorted(codepages.double_byte(number).items()):
        if char in result or ord(char) > 0xFFFF:
            continue
        encoded = char.encode(codec)
        result[char] = encoded[0] << 8 | encoded[1] if len(encoded) == 2 else code
    return result

out = [license_block.rstrip("\n"), "/**", " * @file macencodings.c",
       " * @brief The Macintosh encodings of AFP 2's names, from Apple's mappings.",
       " * Generated by tools/nls/gen_macencodings.py; do not edit.", " */", "",
       "#include <nls/macencoding.h>", "", "// clang-format off"]
structures = []

for number, title, filename, dos in ENCODINGS:
    mapping = canonical(read_apple(filename))
    singles = {code: char for code, char in mapping.items() if code < 0x100}
    pairs = {code: char for code, char in mapping.items() if code >= 0x100}
    assert all(ord(char) <= 0xFFFF for char in mapping.values()), filename
    leads = sorted({code >> 8 for code in read_apple(filename) if code >= 0x100})

    # Bytes Apple leaves out below 0x20 are the controls; every lead byte is no character by itself.
    table = []
    for byte in range(0x100):
        if byte in leads:
            table.append(0xFFFD)
        elif byte in singles:
            table.append(ord(singles[byte]))
        elif byte < 0x20 or byte == 0x7F:
            table.append(byte)
        else:
            table.append(0xFFFD)

    symbol = re.sub(r"[^a-z]+", "_", title.lower()).strip("_")
    out.append("static const uint16_t %s_single[256] = {" % symbol)
    for i in range(0, 256, 12):
        out.append("    " + ", ".join("0x%04X" % value for value in table[i:i + 12]) + ",")
    out.append("};")
    out.append("")

    if not dos:
        structures.append("    {%d, \"%s\", %s_single, 0, NULL, 0, 0, NULL, 0, NULL, NULL, 0}," %
                          (number, title, symbol))
        assert len(structures[-1]) <= 120
        continue

    # The pairs: the ranges the encoding uses, what it lacks of the code page's, what it gives otherwise.
    dos_pairs = codepages.double_byte(dos)
    dos_from = dos_from_unicode(dos)
    trail_first = min(code & 0xFF for code in read_apple(filename) if code >= 0x100)
    trail_last = max(code & 0xFF for code in read_apple(filename) if code >= 0x100)
    lead_ranges = ranges(leads)

    def in_range(code):
        lead, trail = code >> 8, code & 0xFF
        return any(low <= lead <= high for low, high in lead_ranges) and trail_first <= trail <= trail_last

    absent = [code for code in dos_pairs if in_range(code) and code not in pairs]
    overrides = {}
    for code, char in pairs.items():
        assert in_range(code)
        if dos_pairs.get(code) != char or dos_from.get(char) != code:
            overrides[code] = char
    # A pair whose character the code page gives at another pair the encoding has for something else, or lacks, needs
    # no entry: the C code refuses a pair that is overridden or absent.
    by_code = sorted(overrides.items())
    by_char = sorted(range(len(by_code)), key=lambda index: ord(by_code[index][1]))

    out.append("static const uint8_t %s_leads[] = {%s, 0, 0};" %
               (symbol, ", ".join("0x%02X, 0x%02X" % (low, high) for low, high in lead_ranges)))
    out.append("")
    out.append("static const uint16_t %s_overrides[] = {" % symbol)
    for i in range(0, len(by_code), 6):
        out.append("    " + " ".join("0x%04X, 0x%04X," % (code, ord(char)) for code, char in by_code[i:i + 6]))
    out.append("};")
    out.append("")
    out.append("static const uint16_t %s_by_unicode[] = {" % symbol)
    for i in range(0, len(by_char), 16):
        out.append("    " + ", ".join("%d" % index for index in by_char[i:i + 16]) + ",")
    out.append("};")
    out.append("")
    absent_ranges = ranges(absent)
    out.append("static const uint16_t %s_absent[] = {" % symbol)
    for i in range(0, len(absent_ranges), 6):
        out.append("    " + " ".join("0x%04X, 0x%04X," % (low, high) for low, high in absent_ranges[i:i + 6]))
    out.append("};")
    out.append("")
    structures.append("    {%d, \"%s\", %s_single, %d,\n     %s_leads, 0x%02X, 0x%02X,\n     %s_overrides, %d, "
                      "%s_by_unicode,\n     %s_absent, %d}," % (number, title, symbol, dos, symbol, trail_first,
                                                             trail_last, symbol, len(by_code), symbol, symbol,
                                                             len(absent_ranges)))

    # What the C code makes of every pair and every character must be Apple's canonical mapping.
    absent_set = set(absent)
    def decode(code):
        if not in_range(code):
            return None
        if code in overrides:
            return overrides[code]
        if code in absent_set:
            return None
        return dos_pairs.get(code)
    def encode(char):
        if char in overrides.values():
            return min(code for code, value in overrides.items() if value == char)
        code = dos_from.get(char)
        if code is None or not in_range(code) or code in overrides or code in absent_set:
            return None
        return code
    for lead in range(0x81, 0x100):
        for trail in range(0x40, 0x100):
            code = lead << 8 | trail
            assert decode(code) == pairs.get(code), (filename, hex(code))
    for code, char in pairs.items():
        assert encode(char) == code, (filename, hex(code))
    for char, code in dos_from.items():
        if encode(char) is not None:
            assert pairs.get(encode(char)) == char

out.append("const nls_mac_encoding nls_mac_encodings[] = {")
out.extend(structures)
out.append("};")
out.append("")
out.append("// The DOS code pages whose nearest Macintosh encoding is not Mac Roman's, and that encoding's number.")
out.append("const uint16_t nls_mac_nearest[] = {")
items = sorted(NEAREST.items())
for i in range(0, len(items), 8):
    out.append("    " + " ".join("%d, %d," % item for item in items[i:i + 8]))
out.append("    0, 0,")
out.append("};")
out.append("// clang-format on")
out.append("")
out.append("const unsigned nls_mac_encoding_count = sizeof(nls_mac_encodings) / sizeof(nls_mac_encodings[0]);")

print("\n".join(out), end="")