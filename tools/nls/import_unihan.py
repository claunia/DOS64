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
# Takes from the Unihan database the readings the Korean and Chinese input methods need, into third_party/unihan, from
# which tools/nls/gen_ime.py makes FEPKO.DIC and FEPZH.DIC. It is run by hand when a new Unihan is imported, with the
# files of Unihan.zip:
#
#   tools/nls/import_unihan.py --unihan <directory of Unihan.zip's files> --output third_party/unihan
#
# Unihan_FEP.txt keeps, in Unihan's own format, the lines of the characters code pages 936, 949 and 950 have as pairs
# for the Mandarin readings (kMandarin, kHanyuPinlu with how often each is used, kXHC1983, kTGHZ2013), the Hangul
# readings (kHangul), Hong Kong's school grade (kGradeLevel) and the simplified forms of traditional characters
# (kSimplifiedVariant), whose frequencies the traditional ones take.

import argparse
import os

import codepages

FILES = {"Unihan_Readings.txt": ["kMandarin", "kHanyuPinlu", "kXHC1983", "kTGHZ2013", "kHangul"],
         "Unihan_DictionaryLikeData.txt": ["kGradeLevel"],
         "Unihan_Variants.txt": ["kSimplifiedVariant"]}
ORDER = [field for fields in FILES.values() for field in fields]

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--unihan", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    wanted = set()

    for codepage in (936, 949, 950):
        wanted |= set(ord(char) for char in codepages.double_byte(codepage).values())

    header = []
    lines = []

    for name, fields in FILES.items():
        with open(os.path.join(args.unihan, name), encoding="utf-8") as source:
            for line in source:
                line = line.rstrip("\n")

                if line.startswith("#"):
                    if name == "Unihan_Readings.txt" and len(header) < 8:
                        header.append(line)
                    continue

                parts = line.split("\t")

                if len(parts) == 3 and parts[1] in fields and int(parts[0][2:], 16) in wanted:
                    lines.append((int(parts[0][2:], 16), ORDER.index(parts[1]), line))

    header.append("# The lines of " + ", ".join(ORDER[:5]) + ",")
    header.append("# " + ", ".join(ORDER[5:]) + " of the characters of code pages 936, 949 and 950, from")
    header.append("# " + ", ".join(FILES) + ",")
    header.append("# taken by DOS64's tools/nls/import_unihan.py.")
    lines.sort()

    with open(os.path.join(args.output, "Unihan_FEP.txt"), "w", encoding="utf-8", newline="\n") as out:
        out.write("\n".join(header + [line for _, _, line in lines]))

if __name__ == "__main__":
    main()