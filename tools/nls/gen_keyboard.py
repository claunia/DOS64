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
# Generates DOS64's KEYBOARD.SYS, in the format lib/kbd/include/kbd/keyfile.h describes, from the FreeDOS keyboard
# layout sources (third_party/keyb_lay, .KEY files for FreeDOS's KC compiler):
#
#   tools/nls/gen_keyboard.py --output KEYBOARD.SYS third_party/keyb_lay/SOURCE/KEYB/LAYOUTS/*.KEY
#
# A .KEY file gives, for each code page it works with (its submappings), the bytes each key produces in each shift
# plane, on top of a common table, and the dead keys ("diacritics") with their combinations. DOS64 keeps a layout
# once, in Unicode: each code page's table is decoded with that code page, and the code pages are merged, the usual
# ones first, so that a key takes its character from the first code page that gives it one. Only the code pages
# lib/nls knows are read. What the format can do beyond characters, dead keys and the AltGr planes (commands, strings,
# user-defined shift planes) is left out; the Ctrl and Alt planes come from the BIOS's rules instead.

import argparse
import os
import re
import struct
import sys

import codepages

MAGIC = b"DOS64KBD"
VERSION = 1
KEYS = 0x59
CODEPAGES_MAX = 16
DEAD_MAX = 32
PAIRS_MAX = 512
FILE_DEAD = 0x80000000
KEY_CAPS = 0x01
ALT_GR = 0x0001

# The code pages lib/nls converts, and the order in which code pages give a key its character.
SUPPORTED = codepages.SINGLE_BYTE
FIRST = [858, 850, 437]
FALLBACK = 853

# The US layout, which keys the .KEY files leave alone keep: normal and shifted characters, and whether Caps Lock
# shifts them.
US = {0x01: ("\x1b", "\x1b"), 0x02: ("1", "!"), 0x03: ("2", "@"), 0x04: ("3", "#"), 0x05: ("4", "$"),
      0x06: ("5", "%"), 0x07: ("6", "^"), 0x08: ("7", "&"), 0x09: ("8", "*"), 0x0A: ("9", "("), 0x0B: ("0", ")"),
      0x0C: ("-", "_"), 0x0D: ("=", "+"), 0x0E: ("\x08", "\x08"), 0x0F: ("\t", ""), 0x1A: ("[", "{"),
      0x1B: ("]", "}"), 0x1C: ("\r", "\r"), 0x27: (";", ":"), 0x28: ("'", '"'), 0x29: ("`", "~"),
      0x2B: ("\\", "|"), 0x33: (",", "<"), 0x34: (".", ">"), 0x35: ("/", "?"), 0x39: (" ", " "),
      0x56: ("\\", "|")}

LETTER_SCANS = [0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24,
                0x25, 0x26, 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32]

for scan, letter in zip(LETTER_SCANS, "qwertyuiopasdfghjklzxcvbnm"):
    US[scan] = (letter, letter.upper(), True)

# MS-DOS's codes for layouts FreeDOS names otherwise, with the keyboard id MS-DOS gave them.
MSDOS_NAMES = {("SK", 245): "SL"}

# Values of a table cell: None when the cell says nothing (!0, or missing), NOTHING for a key that gives nothing
# (!160, #0), ("dead", n) for diacritic n, or a byte.
NOTHING = "nothing"

NO_CODEPAGE = "no code page DOS64 knows"

class LayoutError(Exception):
    pass

def split(line):
    """Splits a line at blanks, up to a comment. The bytes Unicode also calls blanks (0x85, 0xA0) are characters."""
    tokens = []

    for token in re.split(r"[ \t]+", line.strip(" \t")):
        if token.startswith(";"):
            break
        if token:
            tokens.append(token)

    return tokens

def item(text):
    """Reads one character of a .KEY file: a byte, #n for byte n, or # and a character for that character."""
    if text.startswith("#") and len(text) > 1:
        digits = re.match(r"#(\d{1,3})", text)

        if digits and int(digits.group(1)) < 256:
            return int(digits.group(1)), text[digits.end():]
        return text[1], text[2:]
    return text[0], text[1:]

def value(token):
    if token == "!0":
        return None
    if token.startswith("!C") and token[2:].isdigit():
        return ("dead", int(token[2:]))
    if token.startswith("!") and len(token) > 1:
        # Commands: no operation, layer switches, strings and the rest. None of them is a character.
        return NOTHING if token == "!160" else None

    byte, rest = item(token)

    if rest:
        raise LayoutError("cannot read %r" % token)
    if isinstance(byte, str):
        byte = byte.encode("latin-1")[0]
    return NOTHING if byte == 0 else byte

def parse(path):
    sections = {}
    current = None

    with open(path, "rb") as source:
        for raw in source.read().split(b"\n"):
            line = raw.rstrip(b"\r").decode("latin-1").rstrip(" \t")

            if not line.strip(" \t") or line.lstrip(" \t").startswith(";"):
                continue

            if line.startswith("[") and "]" in line:
                header = line[1:line.index("]")]
                kind, _, name = header.partition(":")
                current = (kind.strip().upper(), name.strip().lower())
                sections.setdefault(current, [])
                continue

            if current:
                sections[current].append(line)

    return sections

def read_keys(lines, planes):
    keys = {}

    for line in lines:
        tokens = split(line)
        head = tokens[0]
        digits = ""

        while head and head[0].isdigit():
            digits += head[0]
            head = head[1:]

        # Lines for what DOS64 does not do, such as keys that change other keys (R), are left out.
        if not digits:
            continue

        scan = int(digits)
        flags = head.upper()
        entry = {"caps": "C" in flags, "default": "X" in flags, "cells": {}, "scan": None}

        for column, token in enumerate(tokens[1:]):
            plane = "normal" if column == 0 else "shifted" if column == 1 else planes.get(column - 2)

            if "S" in flags and "/" in token and token.split("/", 1)[0].isdigit():
                scan_text, token = token.split("/", 1)

                if int(scan_text) and entry["scan"] is None:
                    entry["scan"] = int(scan_text)

            cell = value(token)

            if plane:
                entry["cells"][plane] = cell

        keys[scan] = entry

    return keys

def read_diacritics(lines):
    table = []

    for line in lines:
        tokens = split(line)
        dead, rest = item(tokens[0])

        if rest:
            raise LayoutError("bad diacritic %r" % tokens[0])

        pairs = []

        for token in tokens[1:]:
            base, rest = item(token)
            result, rest = item(rest) if rest else (None, "")

            if result is None or rest:
                raise LayoutError("bad diacritic pair %r" % token)

            pairs.append((base, result))

        table.append((dead, pairs))

    return table

def read_planes(lines):
    planes = {}

    for column, line in enumerate(lines):
        words = split(line.replace("|", " | "))
        wanted = set(words[:words.index("|")] if "|" in words else words)

        if wanted == {"AltGr"}:
            planes[column] = "alt_gr"
        elif wanted == {"Shift", "AltGr"}:
            planes[column] = "shift_alt_gr"

    return planes

def decode(byte, codepage):
    if isinstance(byte, str):
        byte = ord(byte)  # Lines are read as Latin-1, so a character is its byte.
    return codepages.decode(byte, codepage)

def convert(path):
    sections = parse(path)
    planes = read_planes(sections.get(("PLANES", ""), []))
    has_alt_gr = "alt_gr" in planes.values() or "shift_alt_gr" in planes.values()

    def keys_of(name):
        if name in ("", "-"):
            return {}
        return read_keys(sections.get(("KEYS", name.lower()), []), planes)

    def diacritics_of(name):
        if name in ("", "-"):
            return []
        return read_diacritics(sections.get(("DIACRITICS", name.lower()), []))

    common = {}
    common_diacritics = []
    submappings = []

    for line in sections.get(("SUBMAPPINGS", ""), []):
        fields = split(line)
        codepage = int(fields[0])
        keys = fields[1] if len(fields) > 1 else "-"
        diacritics = fields[2] if len(fields) > 2 else "-"

        if codepage == 0:
            common = keys_of(keys)
            common_diacritics = diacritics_of(diacritics)
            continue

        submappings.append((codepage, keys_of(keys), diacritics_of(diacritics)))

    names = []

    for line in sections.get(("GENERAL", ""), []):
        key, _, text = line.partition("=")

        if key.strip().lower() == "name":
            number, _, name = text.partition(",")
            names.append((name.strip().upper(), int(number) if number.strip() else 0))

    # The layers of each code page, in the order the submappings give them.
    layers_of = {}

    for codepage, keys, diacritics in submappings:
        if codepage in SUPPORTED:
            layers_of.setdefault(codepage, []).append((keys, diacritics))

    # Most layouts end with a code page 853 submapping, a Latin fallback for any keyboard; a layout that has only that
    # one, and is not a code page 853 layout, would be another layout under its name.
    if not layers_of or (list(layers_of) == [FALLBACK] and submappings[0][0] != FALLBACK):
        raise LayoutError(NO_CODEPAGE)

    order = [cp for cp in FIRST if cp in layers_of] + [cp for cp in layers_of if cp not in FIRST]
    layer_count = min(2, max(len(layers) for layers in layers_of.values()))
    dead_keys = []  # (character, [(base, result), ...])
    built_layers = []

    def dead_index(character):
        for index, (existing, _) in enumerate(dead_keys):
            if existing == character:
                return index
        if len(dead_keys) >= DEAD_MAX:
            raise LayoutError("too many dead keys")
        dead_keys.append((character, []))
        return len(dead_keys) - 1

    for layer in range(layer_count):
        cells = {}
        scans = {}
        caps = {}
        codepages = []

        for codepage in order:
            if layer >= len(layers_of[codepage]):
                continue

            codepages.append(codepage)
            keys, diacritics = layers_of[codepage][layer]

            if not diacritics:
                diacritics = common_diacritics

            for scan in range(1, KEYS):
                own = keys.get(scan)
                shared = common.get(scan)

                if own and own["default"]:
                    shared = None

                for plane, column in (("normal", 0), ("shifted", 1), ("alt_gr", 2), ("shift_alt_gr", 3)):
                    cell = own["cells"].get(plane) if own else None
                    source = own

                    if cell is None and shared:
                        cell = shared["cells"].get(plane)
                        source = shared

                    # Caps Lock follows the line that gives the key its normal character.
                    if column == 0 and cell is not None and scan not in caps:
                        caps[scan] = source["caps"]

                    if cell is None or cell == NOTHING or (scan, column) in cells:
                        continue

                    if isinstance(cell, tuple):
                        number = cell[1]

                        if number < 1 or number > len(diacritics):
                            continue

                        dead_byte, pairs = diacritics[number - 1]
                        dead_char = decode(dead_byte, codepage)
                        space = [decode(result, codepage) for base, result in pairs if decode(base, codepage) == " "]
                        index = dead_index(space[0] if space and space[0] else dead_char)
                        known = dead_keys[index][1]

                        for base, result in pairs:
                            pair = (decode(base, codepage), decode(result, codepage))

                            if pair[0] and pair[1] and pair[0] != " " and pair not in known:
                                known.append(pair)

                        cells[(scan, column)] = FILE_DEAD | index
                    else:
                        character = decode(cell, codepage)

                        if character:
                            cells[(scan, column)] = ord(character)

                for entry in (own, shared):
                    if entry and entry["scan"] and scan not in scans:
                        scans[scan] = entry["scan"]

        # Keys the layout says nothing about keep the US layout's characters.
        records = []

        for scan in range(KEYS):
            us = US.get(scan)
            chars = [cells.get((scan, column), 0) for column in range(4)]

            for column in (0, 1):
                if not chars[column] and us and (scan, column) not in cells and us[column]:
                    chars[column] = ord(us[column])

            flags = KEY_CAPS if caps.get(scan, bool(us and len(us) > 2)) else 0
            records.append(struct.pack("<IIIIBBH", *chars, scans.get(scan, 0) & 0xFF, flags, 0))

        built_layers.append((codepages, records))

    pairs = []
    dead_records = []

    for character, combinations in dead_keys:
        dead_records.append(struct.pack("<IHH", ord(character), len(pairs), len(combinations)))
        pairs += combinations

    if len(pairs) > PAIRS_MAX:
        raise LayoutError("too many dead key combinations")

    # The code pages the layout is for, in the order the file gives them: the first is its own.
    all_codepages = [cp for cp, keys, diacritics in submappings if cp in layers_of]
    all_codepages = sorted(set(all_codepages), key=all_codepages.index)[:CODEPAGES_MAX]
    primary = names[0] if names else (os.path.splitext(os.path.basename(path))[0].upper(), 0)
    usual_id = next((number for name, number in names if number), 0)

    body = b""

    for codepages, records in built_layers:
        body += struct.pack("<%dH" % CODEPAGES_MAX, *(codepages[:CODEPAGES_MAX] +
                                                   [0] * (CODEPAGES_MAX - len(codepages[:CODEPAGES_MAX]))))
        body += b"".join(records)

    body += b"".join(dead_records)
    body += b"".join(struct.pack("<II", ord(base), ord(result)) for base, result in pairs)

    size = 56 + len(body)
    header = primary[0].encode("ascii")[:8].ljust(8, b"\0")
    header += struct.pack("<HHHHHHI", usual_id, ALT_GR if has_alt_gr else 0, len(built_layers), len(dead_keys),
                          len(pairs), 0, size)
    header += struct.pack("<%dH" % CODEPAGES_MAX, *(all_codepages + [0] * (CODEPAGES_MAX - len(all_codepages))))
    assert len(header) == 56

    names = names or [primary]

    for (name, number), alias in MSDOS_NAMES.items():
        if (name, number) in names:
            names += [(alias, 0), (alias, number)]

    return names, header + body

def main():
    parser = argparse.ArgumentParser(description="Generates DOS64's KEYBOARD.SYS from FreeDOS .KEY files.")
    parser.add_argument("--output", required=True)
    parser.add_argument("sources", nargs="+")
    arguments = parser.parse_args()

    entries = []
    layouts = []
    seen = set()

    for path in sorted(arguments.sources):
        try:
            names, record = convert(path)
        except LayoutError as error:
            # Layouts only for code pages lib/nls does not know are left out without a word.
            if str(error) != NO_CODEPAGE:
                print("%s: skipped: %s" % (os.path.basename(path), error), file=sys.stderr)
            continue

        index = len(layouts)
        layouts.append(record)

        for name, number in names:
            if (name, number) in seen or len(name) > 8:
                continue
            seen.add((name, number))
            entries.append((name, number, index))

    data_start = 16 + 16 * len(entries)
    offsets = []
    position = data_start

    for record in layouts:
        position = (position + 3) & ~3
        offsets.append(position)
        position += len(record)

    data = MAGIC + struct.pack("<HHI", VERSION, len(entries), position)

    for name, number, index in entries:
        data += name.encode("ascii").ljust(8, b"\0") + struct.pack("<HHI", number, 0, offsets[index])

    for record, offset in zip(layouts, offsets):
        data += bytes(offset - len(data)) + record

    with open(arguments.output, "wb") as out:
        out.write(data)

if __name__ == "__main__":
    main()