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
# lib/nls knows are read. Besides the characters of the normal, Shift and AltGr planes and the dead keys, every shift
# plane of the [PLANES] section is kept with its conditions (Ctrl, Alt, Caps Lock, Kana Lock, one Ctrl key...), as are
# the strings keys type, the keypad's decimal character, the scan code each character is given with, keys beyond F12
# and what keys do when released (format version 3). Of the commands, nothing, the decimal character, the user flags
# and the switches between submappings are kept, the last as the layer each submapping became; the others are left to
# the BIOS's rules.

import argparse
import os
import re
import struct
import sys

import codepages

MAGIC = b"DOS64KBD"
VERSION = 3
KEYS = 0x80
CODEPAGES_MAX = 16
DEAD_MAX = 32
PAIRS_MAX = 512
FILE_DEAD = 0x80000000
KEY_CAPS = 0x01
ALT_GR = 0x0001
EXTENDED = 0x0002
FILE_STRING = 0x40000000
FILE_COMMAND = 0x20000000
PLANES_MAX = 8
STRINGS_MAX = 64
LAYERS_MAX = 4
RELEASES_MAX = 4
COLUMNS = 2 + PLANES_MAX
LAYER_COMMAND = 120

# The shift states plane conditions name, as lib/kbd's KBD_PLANE_* and user flags.
PLANE_FLAGS = {"rshift": 0x0001, "lshift": 0x0002, "ctrl": 0x0004, "alt": 0x0008, "scrolllock": 0x0010,
               "numlock": 0x0020, "capslock": 0x0040, "lctrl": 0x0100, "lalt": 0x0200, "rctrl": 0x0400,
               "altgr": 0x0800, "ralt": 0x0800, "shift": 0x4000}
USER_FLAGS = {"kanalock": 0x80}

# The commands a plane may give that DOS64 does something with: the switches between submappings, nothing, the decimal
# character, and the user flags.
SWITCHES = range(120, 140)
COMMANDS = list(SWITCHES) + [160, 161] + list(range(180, 196))

# The code pages lib/nls converts, and the order in which code pages give a key its character.
SUPPORTED = codepages.ALL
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
# (!160, #0), ZERO for a character 0 given with a scan code of its own (the key gives that code alone), ("dead", n) for
# diacritic n, or a byte.
NOTHING = "nothing"
ZERO = "zero"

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

def plane_cell(token):
    """Reads a cell of a shift plane: None when it leaves the key to the BIOS (!0, or missing), ("dead", n),
    ("string", n), ("command", n) or ("byte", b), byte 0 included."""
    if token == "!0":
        return None
    if token.startswith("!C") and token[2:].isdigit():
        return ("dead", int(token[2:]))
    if token.startswith("!") and token[1:].isdigit():
        number = int(token[1:])

        if 1 <= number <= 79:
            return ("string", number)
        return ("command", number) if number in COMMANDS else None

    byte, rest = item(token)

    if rest:
        raise LayoutError("cannot read %r" % token)
    if isinstance(byte, str):
        byte = byte.encode("latin-1")[0]
    return ("byte", byte)

def read_conditions(lines):
    """The conditions of each plane of the [PLANES] section: required and forbidden shift states and user flags."""
    conditions = []

    for line in lines:
        wanted, _, unwanted = line.partition("|")
        condition = [0, 0, 0, 0]

        for index, words in ((0, wanted), (1, unwanted)):
            for word in split(words):
                name = word.lower()

                if name in PLANE_FLAGS:
                    condition[index] |= PLANE_FLAGS[name]
                elif name in USER_FLAGS:
                    condition[2 + index] |= USER_FLAGS[name]
                else:
                    raise LayoutError("unknown shift state %r" % word)

        conditions.append(tuple(condition))

    if len(conditions) > PLANES_MAX:
        raise LayoutError("too many planes")

    return conditions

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
    """The keys of a [KEYS] section, and what the keys of its release lines (R) do when released."""
    keys = {}
    releases = {}

    for line in lines:
        tokens = split(line)
        head = tokens[0]
        release = head[:1].upper() == "R"
        head = head[1:] if release else head
        digits = ""

        while head and head[0].isdigit():
            digits += head[0]
            head = head[1:]

        if not digits:
            continue

        scan = int(digits)
        flags = head.upper()
        entry = {"caps": "C" in flags, "default": "X" in flags, "cells": {}, "scan": None, "columns": [], "scans": [],
                 "column_scans": {}}

        for column, token in enumerate(tokens[1:]):
            plane = "normal" if column == 0 else "shifted" if column == 1 else planes.get(column - 2)
            column_scan = 0

            if "S" in flags and "/" in token and token.split("/", 1)[0].isdigit():
                scan_text, token = token.split("/", 1)
                column_scan = int(scan_text)

                if column_scan and entry["scan"] is None:
                    entry["scan"] = column_scan

            cell = value(token)

            # A character 0 with a scan code of its own gives that scan code alone, such as the Japanese keyboard's
            # Henkan key.
            if cell == NOTHING and column_scan and token.startswith("#"):
                cell = ZERO

            entry["columns"].append(token)
            entry["scans"].append(column_scan if column_scan < 256 else 0)

            if plane:
                entry["cells"][plane] = cell
                entry["column_scans"][plane] = entry["scans"][-1]

        (releases if release else keys)[scan] = entry

    return keys, releases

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
    """The characters of a byte: one, or a letter and its combining marks (D059); None when it is undefined."""
    if isinstance(byte, str):
        byte = ord(byte)  # Lines are read as Latin-1, so a character is its byte.
    return codepages.decode_text(byte, codepage)

def convert(path):
    sections = parse(path)
    planes = read_planes(sections.get(("PLANES", ""), []))
    conditions = read_conditions(sections.get(("PLANES", ""), []))
    has_alt_gr = "alt_gr" in planes.values() or "shift_alt_gr" in planes.values()

    def keys_of(name):
        if name in ("", "-"):
            return {}, {}
        return read_keys(sections.get(("KEYS", name.lower()), []), planes)

    def diacritics_of(name):
        if name in ("", "-"):
            return []
        return read_diacritics(sections.get(("DIACRITICS", name.lower()), []))

    def strings_of(name):
        if name in ("", "-"):
            return []
        return sections.get(("STRINGS", name.lower()), [])

    common = {}
    common_releases = {}
    common_diacritics = []
    common_strings = []
    has_common = False
    submappings = []
    numbered = []  # The code page of each submapping after the common one, as FreeDOS's commands number them.

    for line in sections.get(("SUBMAPPINGS", ""), []):
        fields = split(line)
        codepage = int(fields[0])
        keys = fields[1] if len(fields) > 1 else "-"
        diacritics = fields[2] if len(fields) > 2 else "-"
        strings = fields[3] if len(fields) > 3 else "-"

        if has_common:
            numbered.append(codepage)

        # The first code page 0 submapping is the common one; a later one is a fallback for unknown code pages.
        if codepage == 0 and has_common:
            continue

        if codepage == 0:
            has_common = True
            common, common_releases = keys_of(keys)
            common_diacritics = diacritics_of(diacritics)
            common_strings = strings_of(strings)
            continue

        own, releases = keys_of(keys)
        submappings.append((codepage, own, releases, diacritics_of(diacritics), strings_of(strings)))

    names = []
    decimal = 0

    for line in sections.get(("GENERAL", ""), []):
        key, _, text = line.partition("=")

        if key.strip().lower() == "decimalchar" and text.strip():
            decimal = ord(text.strip()[0])

        if key.strip().lower() == "name":
            number, _, name = text.partition(",")
            names.append((name.strip().upper(), int(number) if number.strip() else 0))

    # The layers of each code page, in the order the submappings give them.
    layers_of = {}

    for codepage, keys, releases, diacritics, strings in submappings:
        if codepage in SUPPORTED:
            layers_of.setdefault(codepage, []).append((keys, releases, diacritics, strings))

    # Most layouts end with a code page 853 submapping, a Latin fallback for any keyboard; a layout that has only that
    # one, and is not a code page 853 layout, would be another layout under its name.
    if not layers_of or (list(layers_of) == [FALLBACK] and submappings[0][0] != FALLBACK):
        raise LayoutError(NO_CODEPAGE)

    order = [cp for cp in FIRST if cp in layers_of] + [cp for cp in layers_of if cp not in FIRST]
    layer_count = min(LAYERS_MAX, max(len(layers) for layers in layers_of.values()))

    def switch_value(number):
        """FreeDOS's command 120 + n chooses submapping n + 1; DOS64 keeps the layer that submapping became, which is
        its place among the submappings of its code page. None when that layer is not kept."""
        index = number - 119

        if index < 1 or index > len(numbered):
            return None

        layer = numbered[:index].count(numbered[index - 1]) - 1
        return FILE_COMMAND | (LAYER_COMMAND + layer) if layer < layer_count else None
    dead_keys = []  # (character, [(base, result), ...])
    built_layers = []
    all_strings = []  # Unicode

    def dead_index(character):
        for index, (existing, _) in enumerate(dead_keys):
            if existing == character:
                return index
        if len(dead_keys) >= DEAD_MAX:
            raise LayoutError("too many dead keys")
        dead_keys.append((character, []))
        return len(dead_keys) - 1

    def dead_value(number, diacritics, codepage):
        """Diacritic number of a submapping as a dead key of the layout, its combinations merged; or None."""
        if number < 1 or number > len(diacritics):
            return None

        dead_byte, pairs = diacritics[number - 1]
        dead_char = decode(dead_byte, codepage)
        space = [decode(result, codepage) for base, result in pairs if decode(base, codepage) == " "]
        index = dead_index(space[0] if space and space[0] else dead_char)
        known = dead_keys[index][1]

        for base, result in pairs:
            pair = (decode(base, codepage), decode(result, codepage))

            if pair[0] and pair[1] and len(pair[0]) == 1 and pair[0] != " " and pair not in known:
                known.append(pair)

        return FILE_DEAD | index

    def add_string(text):
        if text not in all_strings:
            if len(all_strings) >= STRINGS_MAX:
                raise LayoutError("too many strings")
            all_strings.append(text)

        return FILE_STRING | all_strings.index(text)

    def text_value(text):
        """A character as a value of KEYBOARD.SYS; a letter and its combining marks, which one byte of the code page
        stands for (D059), as a string, which lib/kbd turns back into that byte."""
        return ord(text) if len(text) == 1 else add_string(text)

    def string_value(number, strings, codepage):
        """String number of a submapping as a string of the layout, or None when the code page cannot read it."""
        if number < 1 or number > len(strings):
            return None

        text = ""

        for byte in strings[number - 1].strip(" \t").encode("latin-1"):
            char = decode(byte, codepage)

            if char is None:
                return None
            text += char

        return add_string(text)

    def plane_result(cell, diacritics, strings, codepage):
        """A shift plane's cell as a value of KEYBOARD.SYS, or None."""
        kind, number = cell

        if kind == "byte":
            character = decode(number, codepage)
            return text_value(character) if character is not None else None
        if kind == "dead":
            return dead_value(number, diacritics, codepage)
        if kind == "string":
            return string_value(number, strings, codepage)
        if number in SWITCHES:
            return switch_value(number)
        return FILE_COMMAND | number

    built_releases = []

    for layer in range(layer_count):
        cells = {}
        cell_scans = {}
        plane_cells = {}
        plane_scans = {}
        scans = {}
        caps = {}
        codepages = []
        releases = {}

        for codepage in order:
            if layer >= len(layers_of[codepage]):
                continue

            codepages.append(codepage)
            keys, own_releases, diacritics, strings = layers_of[codepage][layer]

            if not diacritics:
                diacritics = common_diacritics
            if not strings:
                strings = common_strings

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

                    column_scan = source["column_scans"].get(plane, 0)

                    if cell == ZERO:
                        cells[(scan, column)] = 0
                        cell_scans[(scan, column)] = column_scan
                    elif isinstance(cell, tuple):
                        dead = dead_value(cell[1], diacritics, codepage)

                        if dead is not None:
                            cells[(scan, column)] = dead
                    else:
                        character = decode(cell, codepage)

                        if character:
                            cells[(scan, column)] = text_value(character)
                            cell_scans[(scan, column)] = column_scan

                for entry in (own, shared):
                    if entry and entry["scan"] and scan not in scans:
                        scans[scan] = entry["scan"]

                # The shift planes: the first code page that gives a key something in a plane gives it.
                for plane in range(len(conditions)):
                    if (scan, plane) in plane_cells:
                        continue

                    cell = None

                    for entry in (own, shared):
                        if entry and len(entry["columns"]) > 2 + plane:
                            cell = plane_cell(entry["columns"][2 + plane])

                            if cell is not None:
                                break

                    if cell is None:
                        continue

                    result = plane_result(cell, diacritics, strings, codepage)

                    if result is not None:
                        plane_cells[(scan, plane)] = result
                        plane_scans[(scan, plane)] = entry["scans"][2 + plane]

            # What keys do when released: the first code page that has a release line for a key gives it.
            for scan, entry in list(own_releases.items()) + list(common_releases.items()):
                if scan in releases or scan >= KEYS or len(releases) >= RELEASES_MAX:
                    continue

                values = []

                for column in range(2 + len(conditions)):
                    cell = plane_cell(entry["columns"][column]) if column < len(entry["columns"]) else None
                    result = None

                    if cell and cell[0] in ("byte", "command"):
                        result = plane_result(cell, diacritics, strings, codepage)

                    values.append(result if result is not None else FILE_COMMAND)

                scans_of = entry["scans"][:2 + len(conditions)]
                releases[scan] = (values, scans_of + [0] * (COLUMNS - len(scans_of)))

        # Keys the layout says nothing about keep the US layout's characters.
        records = []

        for scan in range(KEYS):
            us = US.get(scan)
            chars = [cells.get((scan, column), 0) for column in range(4)]

            for column in (0, 1):
                if not chars[column] and us and (scan, column) not in cells and us[column]:
                    chars[column] = ord(us[column])

            flags = KEY_CAPS if caps.get(scan, bool(us and len(us) > 2)) else 0
            column_scans = bytes(cell_scans.get((scan, column), 0) for column in range(4))
            records.append(struct.pack("<IIII4sBBH", *chars, column_scans, scans.get(scan, 0) & 0xFF, flags, 0))

        values = [plane_cells.get((scan, plane), FILE_COMMAND) for scan in range(KEYS)
                  for plane in range(len(conditions))]
        value_scans = bytes(plane_scans.get((scan, plane), 0) for scan in range(KEYS)
                            for plane in range(len(conditions)))
        built_layers.append((codepages, records, values, value_scans))

        for scan, (release_values, release_scans) in sorted(releases.items()):
            release_values += [FILE_COMMAND] * (COLUMNS - len(release_values))
            built_releases.append(struct.pack("<BB%dB%dI" % (COLUMNS, COLUMNS), scan, layer, *release_scans,
                                              *release_values))

    pairs = []
    dead_records = []

    for character, combinations in dead_keys:
        dead_records.append(struct.pack("<IHH", ord(character) if len(character) == 1 else 0, len(pairs),
                                        len(combinations)))
        pairs += combinations

    if len(pairs) > PAIRS_MAX:
        raise LayoutError("too many dead key combinations")

    # The code pages the layout is for, in the order the file gives them: the first is its own.
    all_codepages = [submapping[0] for submapping in submappings if submapping[0] in layers_of]
    all_codepages = sorted(set(all_codepages), key=all_codepages.index)[:CODEPAGES_MAX]
    primary = names[0] if names else (os.path.splitext(os.path.basename(path))[0].upper(), 0)
    usual_id = next((number for name, number in names if number), 0)

    body = b""

    for codepages, records, values, value_scans in built_layers:
        body += struct.pack("<%dH" % CODEPAGES_MAX, *(codepages[:CODEPAGES_MAX] +
                                                   [0] * (CODEPAGES_MAX - len(codepages[:CODEPAGES_MAX]))))
        body += b"".join(records)

    body += b"".join(dead_records)
    body += b"".join(struct.pack("<II", ord(base), text_value(result)) for base, result in pairs)

    # What the .KEY file gives beyond four characters a key: the decimal character, the planes and the strings.
    flags = ALT_GR if has_alt_gr else 0

    if conditions or all_strings or decimal or built_releases:
        flags |= EXTENDED
        string_chars = [ord(char) for text in all_strings for char in text]
        body += struct.pack("<IHHIHH", decimal, len(conditions), len(all_strings), len(string_chars),
                            len(built_releases), 0)
        body += b"".join(struct.pack("<HHBBH", *condition, 0) for condition in conditions)

        for codepages, records, values, value_scans in built_layers:
            body += struct.pack("<%dI" % len(values), *values)

        all_scans = b"".join(value_scans for codepages, records, values, value_scans in built_layers)
        body += all_scans + bytes(-len(all_scans) % 4)
        body += b"".join(built_releases)

        starts = [0]

        for text in all_strings:
            starts.append(starts[-1] + len(text))

        body += struct.pack("<%dI" % len(starts), *starts)
        body += struct.pack("<%dI" % len(string_chars), *string_chars)

    size = 56 + len(body)
    header = primary[0].encode("ascii")[:8].ljust(8, b"\0")
    header += struct.pack("<HHHHHHI", usual_id, flags, len(built_layers), len(dead_keys), len(pairs), 0, size)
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

    # KEYB without /ID takes a name's id 0; layouts that only give their names with ids, such as Arabic's 462 and 470,
    # get one for the first of them.
    for name, number, index in list(entries):
        if (name, 0) not in seen:
            seen.add((name, 0))
            entries.append((name, 0, index))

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