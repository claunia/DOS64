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
#
# The DOS code pages DOS64 knows, shared by the generators of tools/nls: the Unicode character of each byte, taken
# from Python's codecs where Python has the code page and from the mappings imported in third_party/codepages
# otherwise. Bytes 0x00-0x7F are ASCII in every one of them, as DOS64 keeps them (Python's code page 864 has the Arabic
# percent sign for 0x25; DOS64 keeps the ASCII one). The double-byte code pages give their single bytes here; their
# pairs of bytes come from double_byte().

import codecs
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
MAPPINGS = os.path.join(HERE, "..", "..", "third_party", "codepages")

SINGLE_BYTE = [437, 737, 775, 808, 848, 849, 850, 852, 853, 855, 857, 858, 859, 860, 861, 862, 863, 864, 865, 866, 869,
               872, 1125, 1131]

# Double-byte code pages: Python's codec, and the lead byte ranges, as Windows and DOS give them.
DOUBLE_BYTE = {
    932: ("cp932", [(0x81, 0x9F), (0xE0, 0xFC)]),
    936: ("gbk", [(0x81, 0xFE)]),
    949: ("cp949", [(0x81, 0xFE)]),
    950: ("cp950", [(0x81, 0xFE)]),
}

ALL = sorted(SINGLE_BYTE + list(DOUBLE_BYTE))

# Code pages Python lacks: the file in third_party/codepages that maps them.
FILES = {
    808: "icu/ibm-808_P100-1999.ucm",
    848: "icu/ibm-848_P100-1999.ucm",
    849: "icu/ibm-849_P100-1999.ucm",
    853: "libiconv/cp853.h",
    859: "icu/ibm-859_P100-1999.ucm",
    872: "icu/ibm-872_P100-1999.ucm",
    1131: "icu/ibm-1131_P100-1997.ucm",
}

# Bytes the sources leave undefined, or map otherwise, that DOS fonts give a character: code page 864's 0x9F is the
# tail that completes the initial forms of seen, sheen, sad and dad at the end of a word, in IBM's and CPIDOS's fonts,
# and the FreeDOS Arabic layouts type it after them.
OVERRIDES = {
    864: {0x9F: "\ufe73"},
}

_tables = {}

def _read_ucm(path):
    table = {}

    with open(path, encoding="ascii") as source:
        for line in source:
            match = re.match(r"<U([0-9A-F]{4,6})>\s+\\x([0-9A-F]{2})\s+\|([0-3])", line)

            # |0 maps both ways and |3 from bytes only; |1 is a fallback from Unicode only.
            if match and match.group(3) in "03":
                table.setdefault(int(match.group(2), 16), chr(int(match.group(1), 16)))

    return table

def _read_libiconv(path):
    text = open(path, encoding="ascii").read()
    body = text[text.index("_2uni[128] = {"):]
    body = body[body.index("{") + 1:body.index("};")]
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    values = [int(value, 16) for value in re.findall(r"0x[0-9a-fA-F]+", body)]
    assert len(values) == 128, path
    return {0x80 + i: chr(value) for i, value in enumerate(values) if value != 0xFFFD}

def _python_codec(codepage):
    if codepage in DOUBLE_BYTE:
        return DOUBLE_BYTE[codepage][0]
    return "cp%d" % codepage

def table(codepage):
    """The character of each byte from 0x80 to 0xFF, a dictionary; bytes the code page leaves undefined, and the lead
    bytes of double-byte code pages, are missing."""
    if codepage in _tables:
        return _tables[codepage]

    if codepage in FILES:
        path = os.path.join(MAPPINGS, FILES[codepage])
        mapping = _read_ucm(path) if path.endswith(".ucm") else _read_libiconv(path)
        result = {byte: char for byte, char in mapping.items() if byte >= 0x80}
    elif codepage in SINGLE_BYTE or codepage in DOUBLE_BYTE:
        codec = _python_codec(codepage)
        result = {}

        for byte in range(0x80, 0x100):
            if is_lead(codepage, byte):
                continue
            try:
                char = bytes([byte]).decode(codec)
            except UnicodeDecodeError:
                continue
            if len(char) == 1 and char != "�":
                result[byte] = char
    else:
        raise KeyError("code page %d is not known" % codepage)

    result.update(OVERRIDES.get(codepage, {}))
    _tables[codepage] = result
    return result

def is_lead(codepage, byte):
    if codepage not in DOUBLE_BYTE:
        return False
    return any(low <= byte <= high for low, high in DOUBLE_BYTE[codepage][1])

def decode(byte, codepage):
    """The character of a byte, or None."""
    if byte < 0x80:
        return chr(byte)
    return table(codepage).get(byte)

def encode(text, codepage):
    """The bytes of a text, or None when the code page lacks a character of it. Double-byte code pages give pairs."""
    reverse = _reverse(codepage)
    out = b""

    for char in text:
        if ord(char) < 0x80:
            out += bytes([ord(char)])
        elif char in reverse:
            out += reverse[char]
        else:
            return None

    return out

_reverses = {}

def _reverse(codepage):
    if codepage not in _reverses:
        reverse = {}

        for byte, char in sorted(table(codepage).items()):
            reverse.setdefault(char, bytes([byte]))

        if codepage in DOUBLE_BYTE:
            for code, char in sorted(double_byte(codepage).items()):
                reverse.setdefault(char, bytes([code >> 8, code & 0xFF]))

        _reverses[codepage] = reverse

    return _reverses[codepage]

_doubles = {}

def double_byte(codepage):
    """The characters of a double-byte code page's pairs, by the pair's value (lead byte << 8 | trail byte)."""
    if codepage in _doubles:
        return _doubles[codepage]

    codec, ranges = DOUBLE_BYTE[codepage]
    result = {}

    for low, high in ranges:
        for lead in range(low, high + 1):
            for trail in range(0x40, 0x100):
                try:
                    char = bytes([lead, trail]).decode(codec)
                except UnicodeDecodeError:
                    continue
                if len(char) == 1 and char != "�" and ord(char) >= 0x80:
                    result[lead << 8 | trail] = char

    _doubles[codepage] = result
    return result
