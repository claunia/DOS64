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
# Generates DOS64's COUNTRY.SYS from tools/nls/countries.txt, in the format lib/nls/include/nls/country.h describes:
# for each country and code page, the country information, the upper-case, file name and collating tables and the
# file name terminators, and the DBCS lead byte table. The tables come from the code pages of tools/nls/codepages.py
# and Python's Unicode data:
#
#   tools/nls/gen_country.py --input tools/nls/countries.txt --output COUNTRY.SYS

import argparse
import struct
import unicodedata

import codepages

MAGIC = b"DOS64CTY"
VERSION = 2
DBCS_TABLE_SIZE = 16
ILLEGAL = b".\"/\\[]:|<>+=;,"

# Letters that sort on their own, after the letter given, rather than as that letter with an accent. Lists are of
# upper-case letters; the lower case follows.
COLLATING_RULES = {
    "default": [],
    "da": [("Z", "ÆØÅ")],
    "sv": [("Z", "ÅÄÖ"), ("Ä", "Æ"), ("Ö", "Ø")],
    "is": [("A", "Á"), ("D", "Ð"), ("E", "É"), ("I", "Í"), ("O", "Ó"), ("U", "Ú"), ("Y", "Ý"), ("Z", "ÞÆÖ")],
    "es": [("N", "Ñ")],
    "tr": [("C", "Ç"), ("G", "Ğ"), ("H", "I"), ("I", "İ"), ("O", "Ö"), ("S", "Ş"), ("U", "Ü")],
    "cs": [("C", "Č"), ("R", "Ř"), ("S", "Š"), ("Z", "Ž"), ("D", "Đ")],
    "pl": [("A", "Ą"), ("C", "Ć"), ("E", "Ę"), ("L", "Ł"), ("N", "Ń"), ("O", "Ó"), ("S", "Ś"), ("Z", "ŹŻ")],
    "hu": [("O", "ÖŐ"), ("U", "ÜŰ")],
    "lt": [("C", "Č"), ("S", "Š"), ("Z", "Ž")],
    "lv": [("C", "Č"), ("G", "Ģ"), ("K", "Ķ"), ("L", "Ļ"), ("N", "Ņ"), ("S", "Š"), ("Z", "Ž")],
    "et": [("S", "ŠZŽ"), ("W", "ÕÄÖÜ")],
}

# Letters with no decomposition that sort as a Latin letter.
LATIN_LIKE = {"ß": "S", "Æ": "A", "Ø": "O", "Ð": "D", "Đ": "D", "Þ": "T", "Ł": "L", "Ħ": "H", "Ŀ": "L", "Ŋ": "N",
              "Œ": "O", "ı": "I", "ƒ": "F", "ĸ": "K"}

def decode(byte, codepage):
    return codepages.decode(byte, codepage)

def encode(text, codepage):
    return codepages.encode(text, codepage)

def single_upper(char, codepage, byte):
    upper = char.upper()
    encoded = encode(upper, codepage) if len(upper) == 1 else None
    return encoded[0] if encoded and len(encoded) == 1 else byte

def base_letter(char):
    """The letter a character sorts as, upper case, or None for characters that are not letters."""
    if not char.isalpha():
        return None

    upper = char.upper() if len(char.upper()) == 1 else char

    if upper in LATIN_LIKE:
        return LATIN_LIKE[upper]
    if char in LATIN_LIKE:
        return LATIN_LIKE[char]

    # Arabic presentation forms, as code page 864 has them, sort as their letters.
    form = "NFKD" if 0xFB50 <= ord(upper) <= 0xFEFF else "NFD"
    decomposed = unicodedata.normalize(form, upper)
    return decomposed[0] if decomposed else upper

def alphabet(rules):
    """The order of the letters: the Latin alphabet with the country's own letters where they go, then Greek,
    Cyrillic, Hebrew and Arabic in Unicode order."""
    order = [chr(c) for c in range(ord("A"), ord("Z") + 1)]
    own = set()

    for after, letters in rules:
        own.update(letters)

    for after, letters in rules:
        position = order.index(after) + 1 if after in order else len(order)

        for letter in letters:
            if letter in order:
                order.remove(letter)
                position = order.index(after) + 1 if after in order else len(order)

        for i, letter in enumerate(letters):
            order.insert(position + i, letter)

    order += [chr(c) for c in range(0x391, 0x3AA) if unicodedata.category(chr(c)) == "Lu"]
    order += [chr(c) for c in range(0x400, 0x530) if unicodedata.category(chr(c)) == "Lu"]
    order += [chr(c) for c in range(0x5D0, 0x5EB)]
    order += [chr(c) for c in range(0x621, 0x64B) if unicodedata.category(chr(c)) == "Lo"]
    return order, own

def collating_table(codepage, rule):
    order, own = alphabet(COLLATING_RULES[rule])
    keys = []

    for byte in range(256):
        char = chr(byte) if byte < 0x80 else decode(byte, codepage)
        key = None

        if char is not None and char.isalpha():
            upper = char.upper() if len(char.upper()) == 1 else char

            # Turkish keeps dotted and dotless i apart.
            if rule == "tr" and char == "i":
                upper = "İ"
            if rule == "tr" and char == "ı":
                upper = "I"

            letter = upper if upper in own else base_letter(char)

            if letter in order:
                key = (1, order.index(letter))
            elif letter and letter.upper() in order:
                key = (1, order.index(letter.upper()))

        if key is None:
            # Everything else keeps its place: ASCII punctuation around the letters as in ASCII, other bytes after.
            if byte < 0x41:
                key = (0, byte)
            elif byte < 0x80:
                key = (2, byte)
            else:
                key = (3, byte)

        keys.append(key)

    weights = {key: index for index, key in enumerate(sorted(set(keys)))}

    if len(weights) > 256:
        raise SystemExit("cp%d %s: too many collating weights" % (codepage, rule))

    return bytes(weights[key] for key in keys)

def upper_table(codepage, rule):
    table = []

    for byte in range(0x80, 0x100):
        char = decode(byte, codepage)

        if char is None:
            table.append(byte)
        elif rule == "tr" and char == "ı":
            table.append(ord("I"))
        else:
            table.append(single_upper(char, codepage, byte))

    return bytes(table)

def terminators():
    body = bytes([1, 0x00, 0xFF, 0, 0x00, 0x20, 2, len(ILLEGAL)]) + ILLEGAL
    return struct.pack("<H", len(body)) + body

def dbcs_table(codepage):
    """The DBCS lead byte table of INT 21h AX=6507h: a length word, the ranges of lead bytes and 0, 0, which the
    length counts."""
    ranges = codepages.DOUBLE_BYTE[codepage][1] if codepage in codepages.DOUBLE_BYTE else []
    body = b"".join(bytes(pair) for pair in ranges) + bytes(2)
    table = struct.pack("<H", len(body)) + body
    return table + bytes(DBCS_TABLE_SIZE - len(table))

def separator(text):
    return " " if text == "space" else text

def field(text, codepage, size, what):
    encoded = encode(text, codepage) if text else b""

    if encoded is None or len(encoded) >= size:
        raise SystemExit("%s %r does not fit in code page %d" % (what, text, codepage))

    return encoded + bytes(size - len(encoded))

def country_info(fields, codepage):
    date_order = {"MDY": 0, "DMY": 1, "YMD": 2}[fields["date"]]
    currency = None

    for symbol in fields["currency"].split():
        encoded = encode(symbol, codepage)

        if encoded is not None and len(encoded) < 5:
            currency = symbol
            break

    if currency is None:
        raise SystemExit("country %d: no currency symbol for code page %d" % (fields["code"], codepage))

    info = struct.pack("<H", date_order)
    info += field(currency, codepage, 5, "currency")
    info += field(separator(fields["thousands"]), codepage, 2, "thousands separator")
    info += field(separator(fields["decimal"]), codepage, 2, "decimal separator")
    info += field(separator(fields["date_separator"]), codepage, 2, "date separator")
    info += field(separator(fields["time_separator"]), codepage, 2, "time separator")
    info += bytes([int(fields["currency_format"]), int(fields["digits"]), 1 if fields["clock"] == "24" else 0])
    info += bytes(4)  # DOS's case map routine
    info += field(separator(fields["list"]), codepage, 2, "list separator")
    info += bytes(10)
    assert len(info) == 34
    return info

def read_countries(path):
    names = ["code", "name", "codepages", "date", "currency", "thousands", "decimal", "date_separator",
             "time_separator", "currency_format", "digits", "clock", "list", "rule"]
    countries = []

    with open(path, encoding="utf-8") as source:
        for number, line in enumerate(source, 1):
            line = line.strip()

            if not line or line.startswith("#"):
                continue

            values = [value.strip() for value in line.split("|")]

            if len(values) != len(names):
                raise SystemExit("%s:%d: %d fields, not %d" % (path, number, len(values), len(names)))

            fields = dict(zip(names, values))
            fields["code"] = int(fields["code"])
            fields["codepages"] = [int(cp) for cp in fields["codepages"].split(",")]

            if fields["rule"] not in COLLATING_RULES:
                raise SystemExit("%s:%d: unknown collating rules %s" % (path, number, fields["rule"]))

            countries.append(fields)

    return countries

def main():
    parser = argparse.ArgumentParser(description="Generates DOS64's COUNTRY.SYS.")
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    arguments = parser.parse_args()

    countries = read_countries(arguments.input)
    entries = []
    records = []
    offsets = {}

    for country in countries:
        for codepage in country["codepages"]:
            upper = upper_table(codepage, country["rule"])
            record = (country_info(country, codepage) + upper + upper + collating_table(codepage, country["rule"]) +
                      terminators() + dbcs_table(codepage))

            if record not in offsets:
                offsets[record] = len(records)
                records.append(record)

            entries.append((country["code"], codepage, offsets[record]))

    record_size = len(records[0])
    directory_end = 16 + 8 * len(entries)
    size = directory_end + record_size * len(records)

    data = MAGIC + struct.pack("<HHI", VERSION, len(entries), size)

    for code, codepage, index in entries:
        data += struct.pack("<HHI", code, codepage, directory_end + index * record_size)

    for record in records:
        data += record

    with open(arguments.output, "wb") as out:
        out.write(data)

if __name__ == "__main__":
    main()