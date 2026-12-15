#!/usr/bin/env bash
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
# Writes the files every filesystem test image holds:
#   README.TXT                            "Hello from DOS64\r\n"
#   Long File Name.txt                    "A file with a long name.\r\n"
#   na<i diaeresis>ve caf<e acute>.txt    "Unicode name\r\n"
#   BIG.BIN                               300000 bytes, byte i is (i * 7) mod 251
#   DIR1\Nested Directory\deep.txt        "Deep inside.\r\n"
#   many\file number NNN.txt              150 files, NNN from 000, each holding its number
#
# Usage: source content.sh, then make_content <directory>.

make_content() {
    local content="$1"

    printf 'Hello from DOS64\r\n' > "$content/README.TXT"
    printf 'A file with a long name.\r\n' > "$content/Long File Name.txt"
    printf 'Unicode name\r\n' > "$content/naïve café.txt"
    python3 -c 'import sys; sys.stdout.buffer.write(bytes((i * 7) % 251 for i in range(300000)))' > "$content/BIG.BIN"
    mkdir -p "$content/DIR1/Nested Directory" "$content/many"
    printf 'Deep inside.\r\n' > "$content/DIR1/Nested Directory/deep.txt"

    for i in $(seq -f '%03g' 0 149); do
        printf '%s' "$i" > "$content/many/file number $i.txt"
    done
}