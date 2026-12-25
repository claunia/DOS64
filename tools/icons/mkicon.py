#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""
This file is part of DOS64.
Copyright (c) 2026 Natalia Portillo.

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <https://www.gnu.org/licenses/>.
"""
"""
mkicon.py — Builds a .icon section binary from SVG and PNG files (D344).

Usage:
    mkicon.py --output icon.bin --svg 1=icon.svg [--png 2=icon.png]...

The .icon section format:
    Header (8 bytes): "ICON" signature, version 1, entry count
    Entries (16 bytes each): number, kind (1=SVG, 2=PNG), width, height, offset, size
    Data: the SVG or PNG file contents
"""

import argparse
import struct
import sys


def build_icon_section(entries):
    """Builds the .icon section binary from a list of (number, kind, width, height, data) tuples."""
    header_size = 8  # signature(4) + version(2) + count(2)
    entry_size = 16  # number(2) + kind(2) + width(2) + height(2) + offset(4) + size(4)

    count = len(entries)
    data_offset = header_size + count * entry_size

    header = struct.pack('<4sHH', b'ICON', 1, count)

    entry_bytes = b''
    data_bytes = b''
    offset = data_offset

    for number, kind, width, height, data in entries:
        entry_bytes += struct.pack('<HHHHII', number, kind, width, height, offset, len(data))
        data_bytes += data
        offset += len(data)

    return header + entry_bytes + data_bytes


def main():
    parser = argparse.ArgumentParser(description='Build a .icon section binary')
    parser.add_argument('--output', required=True, help='Output .bin file')
    parser.add_argument('--svg', action='append', default=[],
                        help='SVG icon: number=file.svg (width/height from SVG)')
    parser.add_argument('--png', action='append', default=[],
                        help='PNG icon: number=widthxheight=file.png')
    args = parser.parse_args()

    entries = []

    for svg_spec in args.svg:
        number_str, path = svg_spec.split('=', 1)
        number = int(number_str)
        with open(path, 'rb') as f:
            data = f.read()
        # Parse width/height from SVG (simple regex-based approach)
        import re
        text = data.decode('utf-8', errors='replace')
        w_match = re.search(r'width="(\d+)"', text)
        h_match = re.search(r'height="(\d+)"', text)
        width = int(w_match.group(1)) if w_match else 32
        height = int(h_match.group(1)) if h_match else 32
        entries.append((number, 1, width, height, data))  # kind 1 = SVG

    for png_spec in args.png:
        parts = png_spec.split('=', 2)
        number = int(parts[0])
        width, height = map(int, parts[1].split('x'))
        path = parts[2]
        with open(path, 'rb') as f:
            data = f.read()
        entries.append((number, 2, width, height, data))  # kind 2 = PNG

    if not entries:
        print('No icons specified', file=sys.stderr)
        sys.exit(1)

    section = build_icon_section(entries)

    with open(args.output, 'wb') as f:
        f.write(section)

    print(f'Wrote {args.output}: {len(entries)} icons, {len(section)} bytes')


if __name__ == '__main__':
    main()
