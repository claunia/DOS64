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
# Takes from GNU Unifont the glyphs of the characters the double-byte code pages 932, 936, 949 and 950 can show, into
# third_party/unifont, from which tools/nls/gen_dbcs_font.py makes DBCSFONT.SYS. It is run by hand when a new Unifont
# is imported, with the precompiled .hex files of Unifont's source package (font/precompiled):
#
#   tools/nls/import_unifont.py --unifont unifont-18.0.02.hex --japanese unifont_jp-18.0.02.hex \
#       --output third_party/unifont
#
# unifont-dbcs.hex has the glyph of every character of the four code pages' single bytes and pairs that Unifont has;
# unifont_jp-932.hex has the glyphs of unifont_jp, Unifont's Japanese variant, where they differ for code page 932's
# characters.

import argparse
import os

import codepages

def read_hex(path):
    glyphs = {}

    with open(path, encoding="ascii") as source:
        for line in source:
            code, bitmap = line.strip().split(":")
            glyphs[int(code, 16)] = bitmap

    return glyphs

def characters(codepage):
    found = set(ord(char) for char in codepages.table(codepage).values())

    if codepage in codepages.DOUBLE_BYTE:
        found |= set(ord(char) for char in codepages.double_byte(codepage).values())

    return found

def write_hex(path, glyphs):
    lines = ["%04X:%s" % (code, glyphs[code]) for code in sorted(glyphs)]

    with open(path, "w", encoding="ascii", newline="\n") as out:
        out.write("\n".join(lines))

def main():
    parser = argparse.ArgumentParser(description="Imports the glyphs of the double-byte code pages from Unifont.")
    parser.add_argument("--unifont", required=True)
    parser.add_argument("--japanese", required=True)
    parser.add_argument("--output", required=True)
    arguments = parser.parse_args()

    unifont = read_hex(arguments.unifont)
    japanese = read_hex(arguments.japanese)
    wanted = set()

    for codepage in codepages.DOUBLE_BYTE:
        wanted |= characters(codepage)

    main_glyphs = {code: unifont[code] for code in wanted if code in unifont}
    japanese_glyphs = {code: japanese[code] for code in characters(932)
                       if code in japanese and japanese[code] != unifont.get(code)}

    write_hex(os.path.join(arguments.output, "unifont-dbcs.hex"), main_glyphs)
    write_hex(os.path.join(arguments.output, "unifont_jp-932.hex"), japanese_glyphs)

if __name__ == "__main__":
    main()