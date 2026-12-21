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
# Makes \LOGO.SYS, the start-up logo the loader shows (D271), from DOS64's logo in docs/logo: the PNG, 8 bits
# a channel with alpha, laid over black and written as an uncompressed 24-bit BMP, which the loader reads without a
# PNG decoder of its own.

import argparse
import struct
import sys
import zlib

def read_png(path):
    """The PNG's width, height and rows of RGBA bytes; only 8-bit RGBA or RGB, not interlaced."""
    with open(path, "rb") as f:
        data = f.read()

    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"{path}: not a PNG")

    at, idat, header = 8, b"", None

    while at < len(data):
        length, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + length]
        at += 12 + length

        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        elif kind == b"IEND":
            break

    width, height, depth, colour, _, _, interlace = header

    if depth != 8 or colour not in (2, 6) or interlace:
        sys.exit(f"{path}: only 8-bit RGB or RGBA PNGs without interlacing are read")

    channels = 4 if colour == 6 else 3
    stride = width * channels
    raw = zlib.decompress(idat)
    rows, previous = [], bytearray(stride)

    for y in range(height):
        kind = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])

        for x in range(stride):
            left = line[x - channels] if x >= channels else 0
            up = previous[x]
            corner = previous[x - channels] if x >= channels else 0

            if kind == 1:
                line[x] = (line[x] + left) & 0xFF
            elif kind == 2:
                line[x] = (line[x] + up) & 0xFF
            elif kind == 3:
                line[x] = (line[x] + (left + up) // 2) & 0xFF
            elif kind == 4:
                p = left + up - corner
                pa, pb, pc = abs(p - left), abs(p - up), abs(p - corner)
                line[x] = (line[x] + (left if pa <= pb and pa <= pc else up if pb <= pc else corner)) & 0xFF

        rows.append(bytes(line) if channels == 4 else bytes(b for i in range(width)
                                                            for b in line[i * 3:i * 3 + 3] + b"\xff"))
        previous = line

    return width, height, rows

def write_bmp(path, width, height, rows):
    """A 24-bit BMP, the bottom row first, each pixel over black."""
    stride = (width * 3 + 3) // 4 * 4
    pixels = bytearray()

    for row in reversed(rows):
        line = bytearray()

        for x in range(width):
            r, g, b, a = row[x * 4:x * 4 + 4]
            line += bytes((b * a // 255, g * a // 255, r * a // 255))

        pixels += line + bytes(stride - len(line))

    header = struct.pack("<2sIHHI", b"BM", 54 + len(pixels), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, width, height, 1, 24, 0, len(pixels), 2835, 2835, 0, 0)

    with open(path, "wb") as f:
        f.write(header + info + pixels)

def main():
    parser = argparse.ArgumentParser(description="Makes the start-up logo's BMP from a PNG.")
    parser.add_argument("png")
    parser.add_argument("bmp")
    args = parser.parse_args()

    write_bmp(args.bmp, *read_png(args.png))

if __name__ == "__main__":
    main()