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
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <https://www.gnu.org/licenses/>.
"""
"""
gemicn2svg.py — Converts a GEM/ViewMAX .ICN icon library into MAXVIEW's SVG icon resources (D344).

The .ICN format (decoded from FreeGEM's desktop source, DESKAPP.C app_rdicon(), and verified
against Digital Research's own files):

  [0..1]   WORD  pointer low word to the end of the data in the original memory space
  [2..3]   WORD  base of the name-string pointers (stored pointer - this = file offset of the string)
  [4..]    72 ICONBLK records of 34 bytes each (LONG pointers, OBDEFS.H's ICONBLK):
             LONG ib_pmask   low word = mask bitmap index, 0xFFFFFFFF ends the list
             LONG ib_pdata   low word = data bitmap index
             LONG ib_ptext   -1 when there is no text
             WORD ib_char, ib_xchar, ib_ychar, ib_xicon, ib_yicon,
                  ib_wicon, ib_hicon, ib_xtext, ib_ytext, ib_wtext, ib_htext
  [..]     the bitmaps: one after another, each ib_wicon*ib_hicon/8 bytes, 1 bit a pixel.
           GEM's "standard form" stores each row as big-endian 16-bit words, so on a
           little-endian file the two bytes of every word are swapped; swap them back,
           then read rows MSB first (row stride = ib_wicon/8 bytes).
  [..]     the icon names, NUL-terminated
  [end-64] 32 WORDs of name pointers (stored = file offset + the base above)

A GEM icon is a mask bitmap and a data bitmap: a pixel the mask clears is transparent,
one the mask sets takes the data bit — set is ink, clear is paper. MAXVIEW draws its
icons black on white and swaps the two when the icon is selected, so each icon is
emitted twice: the normal SVG (ink #000000, paper #FFFFFF) and the inverted one
(ink #FFFFFF, paper #000000), transparent elsewhere.

Source art: Digital Research's ViewMAX (DR DOS 6.0, VIEWHI.ICN, 32x32 icons) — MAXVIEW's
namesake — with GEM Desktop 3.11's DESKHI.ICN carrying the same art. GEM has no CD-ROM or
RAM drive icons (1991), so those two are original drawings in the same style, built on the
hard disk icon's own box: drive_cdrom and drive_ram below.

Usage: gemicn2svg.py <VIEWHI.ICN> <output directory>
"""

import struct
import sys
import os

# ----- The .ICN reader. -------------------------------------------------------

def read_icn(path):
    d = open(path, 'rb').read()
    base = struct.unpack_from('<H', d, 2)[0]
    recs = []
    top = 0
    for r in range(72):
        off = 4 + r * 34
        pmask, pdata, ptext = struct.unpack_from('<III', d, off)
        f = struct.unpack_from('<11H', d, off + 12)
        if pmask == 0xFFFFFFFF:
            break
        top = max(top, pmask & 0xFFFF, pdata & 0xFFFF)
        recs.append({
            'mask': pmask & 0xFFFF, 'data': pdata & 0xFFFF,
            'xchar': f[1], 'ychar': f[2],
            'w': f[5], 'h': f[6],
        })
    w, h = recs[0]['w'], recs[0]['h']
    stride = w // 8
    size = stride * h
    start = 4 + 72 * 34
    bitmaps = []
    for i in range(top + 1):
        raw = d[start + i * size: start + (i + 1) * size]
        # Standard form is big-endian words: swap the bytes of each 16-bit word back.
        swapped = bytearray()
        for j in range(0, len(raw), 2):
            swapped.append(raw[j + 1])
            swapped.append(raw[j])
        bitmaps.append(bytes(swapped))
    return recs, bitmaps, w, h, stride


def icon_pixels(recs, bitmaps, w, h, stride, rec):
    """The record's icon as a grid of 0 (transparent), 1 (paper) and 2 (ink)."""
    r = recs[rec]
    mask, data = bitmaps[r['mask']], bitmaps[r['data']]
    px = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            byte = y * stride + x // 8
            bit = 7 - (x % 8)
            if (mask[byte] >> bit) & 1:
                px[y][x] = 2 if (data[byte] >> bit) & 1 else 1
    return px


# ----- Original drive art in GEM's style (GEM 1991 has no CD-ROM or RAM icon). -
# Both reuse the hard disk icon's box — its mask silhouette and its frame — so the
# family matches pixel for pixel; only the art inside the box is new. The drive
# letter goes at (5,11), left of the art, as on the hard disk icon.

def drive_box(recs, bitmaps, w, h, stride):
    """The hard disk icon's mask silhouette and frame as (mask grid, frame grid)."""
    hard = icon_pixels(recs, bitmaps, w, h, stride, 0)  # record 0: the hard disk
    mask = [[1 if hard[y][x] else 0 for x in range(w)] for y in range(h)]
    # The frame is the ink of the hard disk's data bitmap minus its light and grille:
    # take the box border rows/cols only.
    frame = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            if hard[y][x] == 2 and (y in (7, 28) or x in (1, 30)) and 7 <= y <= 28 and 1 <= x <= 30:
                frame[y][x] = 2
    return mask, frame


def cdrom_pixels(recs, bitmaps, w, h, stride):
    mask, frame = drive_box(recs, bitmaps, w, h, stride)
    px = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            if mask[y][x]:
                px[y][x] = 1  # paper inside the silhouette
            if frame[y][x]:
                px[y][x] = 2
    # The disc: a donut centred at (22,17) — outer ring, hole ring, and a shine arc.
    cx, cy = 22, 17
    for y in range(h):
        for x in range(w):
            d2 = (x - cx) ** 2 + (y - cy) ** 2
            d = d2 ** 0.5
            if 6.0 <= d <= 7.2:
                px[y][x] = 2  # outer edge
            elif 1.2 <= d <= 2.4:
                px[y][x] = 2  # centre hole's edge
            elif 3.6 <= d <= 4.4 and (x - cx) < 0 and (y - cy) < 0:
                px[y][x] = 2  # shine arc, upper left of the disc
    return px


def ram_pixels(recs, bitmaps, w, h, stride):
    mask, frame = drive_box(recs, bitmaps, w, h, stride)
    px = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            if mask[y][x]:
                px[y][x] = 1
            if frame[y][x]:
                px[y][x] = 2
    # The chip: a body with pins on both sides and a pin-1 notch.
    for y in range(12, 23):
        for x in range(17, 28):
            if y in (12, 22) or x in (17, 27):
                px[y][x] = 2  # body outline
    for py in (14, 16, 18, 20):
        for x in range(14, 17):
            px[py][x] = 2  # left pins
        for x in range(28, 31):
            px[py][x] = 2  # right pins
    px[13][18] = 2  # pin-1 notch
    px[14][18] = 2
    return px


# ----- SVG emission. ----------------------------------------------------------

def rects_of(px, w, h, want):
    """Maximal rectangles of the pixels equal to @p want: horizontal runs, merged
    upwards when identical, so frames and fills stay few rects."""
    runs = []  # (x, y, w, h)
    open_runs = {}  # (x, w) -> index in runs of the run that can still grow down
    for y in range(h):
        x = 0
        seen = set()
        while x < w:
            if px[y][x] == want:
                x0 = x
                while x < w and px[y][x] == want:
                    x += 1
                key = (x0, x - x0)
                if key in open_runs:
                    runs[open_runs[key]][3] += 1
                else:
                    open_runs[key] = len(runs)
                    runs.append([x0, y, x - x0, 1])
                seen.add(key)
            else:
                x += 1
        for key in list(open_runs):
            if key not in seen:
                del open_runs[key]
    return runs


def svg_of(px, w, h, ink, paper):
    def path(want):
        parts = []
        for (x, y, rw, rh) in rects_of(px, w, h, want):
            parts.append('M%d %dh%dv%dh-%dz' % (x, y, rw, rh, rw))
        return ''.join(parts)

    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d">' % (w, h, w, h)]
    p = path(1)
    if p:
        out.append('<path fill="%s" d="%s"/>' % (paper, p))
    i = path(2)
    if i:
        out.append('<path fill="%s" d="%s"/>' % (ink, i))
    out.append('</svg>')
    return '\n'.join(out) + '\n'


# ----- MAXVIEW's icon set map: set index -> (file name, app record, doc record). -
# The set order is icons_name()'s id array in icons.c; the records are ViewMAX's
# (FreeGEM DESKAPP.H's IA_*/ID_* indices, verified by rendering every record).

SETS = [
    ('accounting', 17, 49),
    ('communications', 20, 52),
    ('database', 11, 43),
    ('draw', 12, 44),
    ('desktop_publishing', 24, 56),
    ('education', 19, 51),
    ('games', 22, 54),
    ('generic', 8, 40),
    ('graph', 15, 47),
    ('multi_function', 18, 50),
    ('outline', 16, 48),
    ('paint', 13, 45),
    ('programmer_tool', 21, 53),
    ('project', 14, 46),
    ('spreadsheet', 9, 41),
    ('word_processor', 10, 42),
]

# Drives in drive_kind's order (items.h): record, or None for the original art.
DRIVES = [
    ('diskette', 1),
    ('hard_disk', 0),
    ('cdrom', None),
    ('network', 4),
    ('ram', None),
]

FOLDER_REC = 2


def main():
    if len(sys.argv) != 3:
        sys.stderr.write('usage: gemicn2svg.py <VIEWHI.ICN> <output directory>\n')
        return 1

    recs, bitmaps, w, h, stride = read_icn(sys.argv[1])
    outdir = sys.argv[2]
    os.makedirs(outdir, exist_ok=True)

    manifest = []  # (data number, file name, comment)

    def emit(name, px, number, comment):
        normal = svg_of(px, w, h, '#000000', '#FFFFFF')
        inverted = svg_of(px, w, h, '#FFFFFF', '#000000')
        with open(os.path.join(outdir, name + '.svg'), 'w') as f:
            f.write(normal)
        with open(os.path.join(outdir, name + '_inv.svg'), 'w') as f:
            f.write(inverted)
        manifest.append((number, name + '.svg', comment))
        manifest.append((number + 1, name + '_inv.svg', comment + ' (selected)'))

    number = 1
    for i, (name, app_rec, doc_rec) in enumerate(SETS):
        emit('app_%02d_%s' % (i, name), icon_pixels(recs, bitmaps, w, h, stride, app_rec),
             number, 'app icon, set %d %s' % (i, name))
        number += 2
    for i, (name, app_rec, doc_rec) in enumerate(SETS):
        emit('doc_%02d_%s' % (i, name), icon_pixels(recs, bitmaps, w, h, stride, doc_rec),
             number, 'document icon, set %d %s' % (i, name))
        number += 2
    emit('folder', icon_pixels(recs, bitmaps, w, h, stride, FOLDER_REC), number, 'folder')
    number += 2
    for name, rec in DRIVES:
        if rec is None:
            px = cdrom_pixels(recs, bitmaps, w, h, stride) if name == 'cdrom' else ram_pixels(recs, bitmaps, w, h, stride)
        else:
            px = icon_pixels(recs, bitmaps, w, h, stride, rec)
        emit('drive_' + name, px, number, '%s drive' % name.replace('_', ' '))
        number += 2

    for (n, fname, comment) in manifest:
        print('DATA %2d "%s" ; %s' % (n, fname, comment))
    return 0


if __name__ == '__main__':
    sys.exit(main())
