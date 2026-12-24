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
# The files of the m31-afp scenario's Netatalk volume, written into a directory: long names, names longer than AFP 2's
# 31 characters, names outside ASCII (in Mac Roman and outside it), names that differ only in case, a deep tree, a
# large file, many entries, an empty file and folder. Every file is dated 2026-12-24 12:00:00 UTC.
#
# Usage: content.py <directory>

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
    full = os.path.join(root, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, 'wb') as f:
        f.write(data)

def main(argv):
    if len(argv) != 2:
        print('usage: content.py <directory>', file=sys.stderr)
        return 2
    root = argv[1]
    os.makedirs(root, exist_ok=True)
    if os.listdir(root):
        print(f'content.py: {root} is not empty', file=sys.stderr)
        return 1

    write(root, 'Long file name.txt', b'Hello from Netatalk\n')
    write(root, 'Sub Dir/inner.txt', b'Inside a folder with a long name\n')
    write(root, 'A name longer than thirty-one characters.txt', b'AFP 3 names reach 255 characters\n')
    deep = '/'.join(f'Level {n}' for n in range(1, 9))
    write(root, f'Deep/{deep}/deep.txt', b'Eight folders down\n')
    write(root, 'large.bin', large_data())
    for n in range(1, 301):
        write(root, f'Many/Entry number {n:03}.txt', f'Entry {n}\n'.encode())
    write(root, 'Caf\u00e9 cr\u00e8me.txt', 'Un caf\u00e9 cr\u00e8me\n'.encode())
    write(root, '\u65e5\u672c\u8a9e.txt', 'Japanese name, in Mac Japanese for AFP 2\n'.encode())
    write(root, '\u0420\u0443\u0441\u0441\u043a\u0438\u0439.txt', 'Russian name, Mac Cyrillic for AFP 2\n'.encode())
    write(root, 'Case/Name.txt', b'Mixed case\n')
    write(root, 'Case/NAME.TXT', b'Upper case\n')
    write(root, 'empty.txt', b'')
    os.makedirs(os.path.join(root, 'Empty dir'))

    for path, dirs, files in os.walk(root, topdown=False):
        for name in files + dirs:
            os.utime(os.path.join(path, name), (TIME, TIME), follow_symlinks=False)
    os.utime(root, (TIME, TIME))
    return 0

if __name__ == '__main__':
    sys.exit(main(sys.argv))