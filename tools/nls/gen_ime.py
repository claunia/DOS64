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
# Generates the input methods' dictionaries, in the format lib/ime/include/ime/dict.h describes (decision D060):
#
#   tools/nls/gen_ime.py --skk third_party/skk-jisyo/SKK-JISYO.ML --unihan third_party/unihan/Unihan_FEP.txt \
#       --output <directory>
#
# FEPJA.DIC has SKK-JISYO's readings and the words of each that code page 932 has, in SKK's order. FEPKO.DIC has the
# hanja of code page 949 by their Hangul readings (Unihan's kHangul). FEPZH.DIC has the characters of code pages 936
# and 950 by their toneless pinyin (kMandarin, kHanyuPinlu, kXHC1983 and kTGHZ2013), each with its tone, the most used
# first: by the Xiandai Hanyu Pinlu Cidian's counts of each reading (kHanyuPinlu), a traditional character with those
# of its simplified form but after it, then by Hong Kong's school grade (kGradeLevel), then the first level of GB 2312
# and Big5.

import argparse
import os
import re
import struct
import unicodedata

import codepages

MAGIC = b"DOS64FEP"
VERSION = 1
JAPANESE, KOREAN, CHINESE = 1, 2, 3
HEADER = 24

def write_dictionary(path, language, entries):
    """Writes readings and their candidates: a header, the index and the entries, in the order of the readings."""
    readings = sorted(entries, key=lambda reading: reading.encode("utf-8"))
    body = bytearray()
    offsets = []
    start = HEADER + 4 * len(readings)

    for reading in readings:
        offsets.append(start + len(body))
        body += reading.encode("utf-8") + b"\0"

        for candidate in entries[reading]:
            body += candidate.encode("utf-8") + b"\0"

        body += b"\0"

    body += b"\0"
    size = start + len(body)
    header = MAGIC + struct.pack("<HHIII", VERSION, language, len(readings), HEADER, size)

    with open(path, "wb") as out:
        out.write(header + b"".join(struct.pack("<I", offset) for offset in offsets) + body)

def encodable(text, codec):
    try:
        text.encode(codec)
        return True
    except UnicodeEncodeError:
        return False

def is_hiragana(char):
    return "ぁ" <= char <= "ゟ" or char == "ー"

def japanese(path):
    """SKK-JISYO's readings and the candidates of each code page 932 has."""
    entries = {}

    with open(path, "rb") as source:
        for raw in source:
            line = raw.rstrip(b"\r\n").decode("euc_jis_2004", errors="replace")

            if not line or line.startswith(";;") or " /" not in line:
                continue

            reading, _, rest = line.partition(" /")

            # Okuri-ari readings end with a letter; numeric (#) and prefix or suffix (>) readings are SKK's own.
            stem = reading[:-1] if reading[-1:].isascii() and reading[-1:].isalpha() else reading

            if not stem or not all(is_hiragana(char) for char in stem):
                continue

            # The okurigana blocks ([く/書/]) repeat candidates of the entry for one okurigana.
            rest = re.sub(r"\[[^\]]*\]/", "", rest)
            words = []

            for word in rest.split("/"):
                word = word.split(";", 1)[0]

                if not word or word.startswith("(") or "�" in word or not encodable(word, "cp932"):
                    continue
                if word not in words:
                    words.append(word)

            if words:
                entries.setdefault(reading, [])
                entries[reading] += [word for word in words if word not in entries[reading]]

    return entries

TONES = {"̄": 1, "́": 2, "̌": 3, "̀": 4}

def pinyin(syllable):
    """A pinyin syllable with tone marks as its toneless ASCII, with v for ü, and its tone; None for others."""
    tone = 5
    letters = ""

    for char in unicodedata.normalize("NFD", syllable.lower()):
        if char in TONES:
            tone = TONES[char]
        elif char == "̈":
            letters = letters[:-1] + "v" if letters.endswith("u") else letters
        elif "a" <= char <= "z":
            letters += char
        else:
            return None

    return (letters, tone) if letters else None

def read_unihan(path):
    fields = {}

    with open(path, encoding="utf-8") as source:
        for line in source:
            if line.startswith("#"):
                continue

            code, field, value = line.rstrip("\n").split("\t")
            fields.setdefault(field, {})[chr(int(code[2:], 16))] = value

    return fields

def chinese(fields):
    """The characters of 936 and 950 by toneless pinyin, each with its tone, the most used first."""
    gbk = codepages.double_byte(936)
    big5 = codepages.double_byte(950)
    level = {}  # 0 for GB 2312's and Big5's first level, the common characters.

    for code, char in gbk.items():
        level[char] = 0 if 0xB0A1 <= code <= 0xD7FE else min(level.get(char, 1), 1)
    for code, char in big5.items():
        level[char] = 0 if 0xA440 <= code <= 0xC67E else min(level.get(char, 1), 1)

    counts = {}  # (char, letters, tone): how often the Pinlu Cidian has that reading

    for char, value in fields.get("kHanyuPinlu", {}).items():
        for item in value.split():
            match = re.match(r"(.+)\((\d+)\)", item)
            read = match and pinyin(match.group(1))

            if read:
                counts[(char,) + read] = int(match.group(2))

    simplified = {}

    for char, value in fields.get("kSimplifiedVariant", {}).items():
        simplified[char] = [chr(int(code[2:], 16)) for code in value.split()]

    grades = {char: int(value) for char, value in fields.get("kGradeLevel", {}).items()}
    readings = {}  # char: [(letters, tone), ...], the main reading first

    for field in ("kMandarin", "kHanyuPinlu", "kXHC1983", "kTGHZ2013"):
        for char, value in fields.get(field, {}).items():
            for item in value.split():
                item = re.sub(r"\(\d+\)$", "", item.split(":")[-1])

                for syllable in item.split(","):
                    read = pinyin(syllable)

                    if read and read not in readings.setdefault(char, []):
                        readings[char].append(read)

    def count(char, read):
        found = counts.get((char,) + read, 0)

        for other in simplified.get(char, []):
            found = max(found, counts.get((other,) + read, 0))

        return found

    entries = {}

    for char, reads in readings.items():
        if char not in level:
            continue

        for place, read in enumerate(reads):
            traditional = any(other != char for other in simplified.get(char, []))
            rank = (-count(char, read), traditional, grades.get(char, 9), level[char], min(place, 1), ord(char))
            entries.setdefault(read[0], []).append((rank, "%d%s" % (read[1], char)))

    return {reading: [text for _, text in sorted(items)] for reading, items in entries.items()}

def korean(fields):
    """The hanja of 949 by their Hangul readings, the most used first."""
    uhc = {char: code for code, char in codepages.double_byte(949).items()}
    counts = {}

    for char, value in fields.get("kHanyuPinlu", {}).items():
        counts[char] = sum(int(n) for n in re.findall(r"\((\d+)\)", value))

    for char, value in fields.get("kSimplifiedVariant", {}).items():
        for code in value.split():
            counts[char] = max(counts.get(char, 0), counts.get(chr(int(code[2:], 16)), 0))

    grades = {char: int(value) for char, value in fields.get("kGradeLevel", {}).items()}
    entries = {}

    for char, value in fields.get("kHangul", {}).items():
        if char not in uhc:
            continue

        for item in value.split():
            syllable = item.split(":")[0]
            rank = (-counts.get(char, 0), grades.get(char, 9), uhc[char])
            entries.setdefault(syllable, []).append((rank, char))

    return {reading: [char for _, char in sorted(items)] for reading, items in entries.items()}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--skk", required=True)
    parser.add_argument("--unihan", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    fields = read_unihan(args.unihan)
    write_dictionary(os.path.join(args.output, "FEPJA.DIC"), JAPANESE, japanese(args.skk))
    write_dictionary(os.path.join(args.output, "FEPKO.DIC"), KOREAN, korean(fields))
    write_dictionary(os.path.join(args.output, "FEPZH.DIC"), CHINESE, chinese(fields))

if __name__ == "__main__":
    main()