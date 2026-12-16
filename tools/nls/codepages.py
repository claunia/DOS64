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
# otherwise. FreeDOS's own code pages, and the others only CPIDOS's fonts define, come from DOSBox Staging's mapping,
# checked glyph by glyph against the fonts (FREEDOS, below). Bytes 0x00-0x7F are ASCII in every one of them, as DOS64
# keeps them (Python's code page 864 has the Arabic percent sign for 0x25; DOS64 keeps the ASCII one). The double-byte
# code pages give their single bytes here; their pairs of bytes come from double_byte().

import codecs
import os
import re
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
MAPPINGS = os.path.join(HERE, "..", "..", "third_party", "codepages")

# FreeDOS's own code pages (the 30000 series, 899, 58152 and the like, by Henrique Peron) and the other code pages of
# CPIDOS's fonts that Python lacks, which DOSBox Staging's mapping defines. Its tables were checked against the CPIDOS
# fonts by comparing each byte's glyph with the glyphs that the code pages with published mappings give characters:
# FONT_FIXES and APPROXIMATE below are what that changed.
FREEDOS = ([113, 667, 668, 770, 771, 772, 773, 774, 777, 778, 790, 851, 867, 895, 899, 991, 1116, 1117, 1118, 1119,
            3012, 3021, 3845, 3846, 3848] + list(range(30000, 30035)) +
           [30039, 30040, 58152, 58210, 58335, 59234, 59829, 60258, 60853, 62306])

SINGLE_BYTE = sorted([437, 737, 775, 808, 848, 849, 850, 852, 853, 855, 856, 857, 858, 859, 860, 861, 862, 863, 864,
                      865, 866, 869, 872, 1125, 1131] + FREEDOS)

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
# and the FreeDOS Arabic layouts type it after them. FreeDOS's fonts of 852, 853, 856, 857, 869 and 1125, which are the
# ones DOS64 shows (D059), differ from IBM's and Microsoft's tables: 852's AAh, 856's ADh, 857's D5h and 869's 87h are
# the euro sign; 853 has the euro, cent, yen, lira and spesmilo signs, the plus-minus sign and a middle dot where its
# table has nothing, 856 the new shekel sign at 9Fh, and 1125 the division and plus-minus signs at FAh and FBh, where
# IBM's has the middle dot and the square root.
OVERRIDES = {
    852: {0xAA: "\u20ac"},
    853: {0xAA: "\u20ac", 0xD0: "\u00a2", 0xD1: "\u00a5", 0xDD: "\u20a4", 0xEE: "\u00b7", 0xF1: "\u00b1",
          0xFB: "\u20b7"},
    856: {0x9F: "\u20aa", 0xAD: "\u20ac"},
    857: {0xD5: "\u20ac"},
    864: {0x9F: "\ufe73"},
    869: {0x87: "\u20ac"},
    1125: {0xFA: "\u00f7", 0xFB: "\u00b1"},
}

DOSBOX = os.path.join(MAPPINGS, "dosbox-staging")

# Where the CPIDOS font shows another character than DOSBox Staging's table gives: the glyph is the same as another
# code page's for that character, and not a letter of another script drawn alike (Cyrillic and Latin letters, Cherokee
# letters, which keep DOSBox Staging's). The Baltic code pages 773, 774 and 1118 have code page 775's symbols where
# the table has box drawing; 30025's D with hook and tail, which Unicode lacks, is drawn as the African D. A string is
# a letter and its combining marks (D059): 30027's breves, which its Beninese layout types with its breve dead key
# (FreeDOS's BN.KEY: u, open e and open o), where the table has a caron or another letter; 30030's z with a breve,
# which the table gives as e with an acute; and 30006's A with breve, which the table gives a dot above too.
FONT_FIXES = {
    770: {0xA9: 0x201C},
    772: {0xD8: 0x017E, 0xD9: 0x2518},
    773: {0xB5: 0x00B1, 0xB7: 0x201C, 0xB8: 0x00BE, 0xBD: 0x00B6, 0xBE: 0x00A7, 0xC6: 0x00F7, 0xD0: 0x00B0,
          0xD2: 0x2219, 0xD3: 0x00B7, 0xD4: 0x00B9, 0xD5: 0x201E, 0xD6: 0x00B3, 0xD7: 0x00AD, 0xD8: 0x00B2},
    774: {0xB7: 0x0118, 0xC7: 0x016A, 0xE1: 0x00DF, 0xEF: 0x2229, 0xF4: 0x2320, 0xF5: 0x2321},
    778: {0xC2: 0x025C, 0xDB: 0x2588},
    790: {0x9D: 0x201E, 0xA9: 0x201D},
    851: {0xEF: 0x0384},
    991: {0xA8: 0x00A7},
    1116: {0xD0: 0x0161, 0xD1: 0x0160, 0xD2: 0x00CA},
    1118: {0xB7: 0x0118, 0xC7: 0x016A, 0xE1: 0x00DF, 0xEF: 0x2229, 0xF4: 0x2320, 0xF5: 0x2321},
    1119: {0xD8: 0x017E, 0xD9: 0x2518},
    3848: {0xBA: 0x00DD, 0xBD: 0x00B4, 0xDA: 0x00FD},
    30000: {0xF8: 0x00B0},
    30002: {0xFD: 0x20AC, 0xFE: 0x25A0},
    30004: {0xD3: 0x0118},
    30006: {0xC5: 0x0102},
    30025: {0xFB: 0x0189},
    30027: {0xE7: "\u025b\u0306", 0xE8: "\u0190\u0306", 0xF4: 0x016D, 0xF6: 0x016C, 0xFC: "\u0254\u0306",
            0xFD: "\u0186\u0306"},
    30030: {0xF7: "z\u0306"},
    30032: {0xF9: 0x00B7},
    30039: {0xFA: 0x00AB, 0xFB: 0x00BB},
    58335: {0xA8: 0x00A7},
}

# Bytes left undefined: 58335's 97h, whose glyph is the u with grave of 81h again, so that every character has one byte
# and text converts back to the bytes it came from.
UNDEFINED = {
    58335: [0x97],
}

# The longest letter with combining marks a byte stands for, in characters (D059): 777's i with ogonek, dot above and
# tilde, decomposed.
SEQUENCE_MAX = 4

# Code page 60853's capitals are Mtavruli, the Mkhedruli letters' capitals, which DOSBox Staging gives the old
# Asomtavruli letters' code points; Unicode has them in the same order.
MTAVRULI = [60853]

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

def _characters(fields):
    """The characters of a line of DOSBox Staging's mapping: one, or a letter and its combining marks, in NFC."""
    return unicodedata.normalize("NFC", "".join(chr(int(field, 16)) for field in fields)) if fields else None

def _read_dosbox_file(directory, name):
    table = {}

    with open(os.path.join(DOSBOX, directory, name), encoding="utf-8") as source:
        for line in source:
            fields = line.split("#")[0].split()

            if fields and fields[0].startswith("0x"):
                table[int(fields[0], 16)] = _characters(fields[1:])

    return table

_dosbox_blocks = {}

def _dosbox(codepage):
    """A code page of DOSBox Staging's MAIN.TXT: its lines, on top of the code page or file it extends."""
    if not _dosbox_blocks:
        current = None

        with open(os.path.join(DOSBOX, "mapping", "MAIN.TXT"), encoding="utf-8") as source:
            for line in source:
                text = line.split("#")[0].strip()
                match = re.match(r"CODEPAGE\s+(\d+)(?:\s+DUPLICATES\s+(\d+))?$", text)

                if match:
                    current = int(match.group(1))
                    _dosbox_blocks[current] = [("duplicates", int(match.group(2)))] if match.group(2) else []

                    if match.group(2):
                        current = None
                elif current is not None and text:
                    _dosbox_blocks[current].append(text)

    own = {}
    base = {}

    for item in _dosbox_blocks[codepage]:
        if isinstance(item, tuple):
            return _dosbox(item[1])

        fields = item.split()

        if fields[0].startswith("0x"):
            own[int(fields[0], 16)] = _characters(fields[1:])
        elif fields[:2] == ["EXTENDS", "CODEPAGE"]:
            extended = int(fields[2])
            # The code pages Python has are taken from Python, as DOS64's own tables of them are.
            base = dict(_dosbox(extended)) if extended in FREEDOS else dict(table(extended))
        elif fields[:2] == ["EXTENDS", "FILE"]:
            base = _read_dosbox_file(fields[2], fields[3])

    base.update(own)
    return {byte: char for byte, char in base.items() if byte >= 0x80}

def _freedos(codepage):
    result = dict(_dosbox(codepage))

    if codepage in MTAVRULI:
        result = {byte: chr(ord(char) - 0x10A0 + 0x1C90) if char and len(char) == 1 and 0x10A0 <= ord(char) <= 0x10C5
                  else char
                  for byte, char in result.items()}

    for byte, code in FONT_FIXES.get(codepage, {}).items():
        result[byte] = chr(code) if isinstance(code, int) else code

    for byte in UNDEFINED.get(codepage, []):
        result[byte] = None

    return {byte: char for byte, char in result.items() if char}

def _python_codec(codepage):
    if codepage in DOUBLE_BYTE:
        return DOUBLE_BYTE[codepage][0]
    return "cp%d" % codepage

def table(codepage):
    """The character of each byte from 0x80 to 0xFF, a dictionary; bytes the code page leaves undefined, the lead bytes
    of double-byte code pages and the bytes that stand for a letter and its combining marks (sequences()) are
    missing."""
    return {byte: text for byte, text in _texts(codepage).items() if len(text) == 1}

def sequences(codepage):
    """The bytes that stand for a letter and its combining marks, which Unicode has no character for: the characters
    of each, in NFC (D059)."""
    return {byte: text for byte, text in _texts(codepage).items() if len(text) > 1}

def _texts(codepage):
    if codepage in _tables:
        return _tables[codepage]

    if codepage in FREEDOS:
        result = _freedos(codepage)
    elif codepage in FILES:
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

    # Every character, and every sequence, has one byte, and a sequence is no character in NFC, so that text converts
    # back to the bytes it came from.
    assert len(set(result.values())) == len(result), codepage
    for text in result.values():
        assert len(text) == 1 or (unicodedata.normalize("NFC", text) == text and
                                  len(unicodedata.normalize("NFD", text)) <= SEQUENCE_MAX), (codepage, text)

    _tables[codepage] = result
    return result

def is_lead(codepage, byte):
    if codepage not in DOUBLE_BYTE:
        return False
    return any(low <= byte <= high for low, high in DOUBLE_BYTE[codepage][1])

def decode(byte, codepage):
    """The character of a byte, or None; None too for a byte that stands for a sequence (decode_text)."""
    if byte < 0x80:
        return chr(byte)
    return table(codepage).get(byte)

def decode_text(byte, codepage):
    """The characters of a byte: one, or a letter and its combining marks; None when it is undefined."""
    if byte < 0x80:
        return chr(byte)
    return _texts(codepage).get(byte)

def sequence_forms(text):
    """The forms of a sequence that convert to its byte: NFC, and NFD when it differs."""
    forms = [unicodedata.normalize("NFC", text)]
    decomposed = unicodedata.normalize("NFD", text)
    return forms + [decomposed] if decomposed != forms[0] else forms

def encode(text, codepage):
    """The bytes of a text, or None when the code page lacks a character of it. Double-byte code pages give pairs; a
    letter and its combining marks, in NFC or NFD, give their byte where the code page has one."""
    reverse = _reverse(codepage)
    forms = sorted(((form, byte) for byte, sequence in sequences(codepage).items()
                    for form in sequence_forms(sequence)), key=lambda item: -len(item[0]))
    out = b""
    at = 0

    while at < len(text):
        match = next(((form, byte) for form, byte in forms if text.startswith(form, at)), None)
        char = text[at]

        if match:
            out += bytes([match[1]])
            at += len(match[0])
            continue

        if ord(char) < 0x80:
            out += bytes([ord(char)])
        elif char in reverse:
            out += reverse[char]
        else:
            return None

        at += 1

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