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
# The m32-vboxsf scenario's shared folders, written into two directories: Projects, with long names, names outside
# ASCII, names that differ only in case, a name DOS cannot take, a large file, many entries, an empty file and folder;
# and ReadOnly, which VirtualBox shares read-only. Every file is dated 2026-12-24 12:00:00 UTC.
#
# Usage: content.py <projects directory> <read-only directory>

import hashlib
import os
import sys

TIME = 1798113600  # 2026-12-24 12:00:00 UTC
LARGE_SIZE = 3000000

def large_data():
    blocks = []
    for i in range((LARGE_SIZE + 31) // 32):
        blocks.append(hashlib.sha256(i.to_bytes(4, 'little')).digest())
    return b''.join(blocks)[:LARGE_SIZE]

def write(root, path, data):
    full = os.path.join(root, *path.split('/'))
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, 'wb') as f:
        f.write(data)
    os.utime(full, (TIME, TIME))

def main():
    if len(sys.argv) != 3:
        sys.exit('usage: content.py <projects directory> <read-only directory>')

    projects, read_only = sys.argv[1], sys.argv[2]

    write(projects, 'Long file name.txt', b'Hello from the VirtualBox host.\r\n')
    write(projects, 'Sub Dir/inner.txt', b'A file in a directory with a long name.\r\n')
    write(projects, 'Sub Dir/Deeper level/deep file.txt', b'Two levels down.\r\n')
    write(projects, 'Caf\u00e9 cr\u00e8me.txt', b'Accents.\r\n')
    write(projects, '\u65e5\u672c\u8a9e.txt', b'Japanese name.\r\n')
    write(projects, 'Case/Name.txt', b'Mixed case.\r\n')
    write(projects, 'Case/NAME.TXT', b'Upper case.\r\n')
    write(projects, 'colon:and?.txt', b'A name DOS cannot take.\r\n')
    write(projects, 'large.bin', large_data())
    write(projects, 'empty.txt', b'')

    for i in range(1, 121):
        write(projects, 'Many/Entry number %03d.txt' % i, b'Entry %d\r\n' % i)

    os.makedirs(os.path.join(projects, 'Empty dir'), exist_ok=True)

    for directory in ('Sub Dir/Deeper level', 'Sub Dir', 'Case', 'Many', 'Empty dir'):
        os.utime(os.path.join(projects, *directory.split('/')), (TIME, TIME))

    write(read_only, 'Read me.txt', b'This folder is shared read-only.\r\n')

main()