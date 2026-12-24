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
# The files of the m31-nfs scenario's export, written into a directory: long names, a deep tree, a large file, many
# entries, names outside ASCII and names that differ only in case, an empty file and folder, a symbolic link, and files
# of several Unix modes. An unprivileged user cannot give a file to another user, so the owners other than the user
# (root, another user, nobody) are written to the OWNERS file, as lines of "path uid gid", for nfstool.py push to set
# on the copy in ganesha's memory, where the export takes AUTH_SYS's root as root. On the folder itself, a file gets
# one of the user's other groups when the user has one. Every file is dated 2026-12-24 12:00:00 UTC.
#
# Usage: content.py <directory> <owners>

import hashlib
import os
import sys

TIME = 1798113600  # 2026-12-24 12:00:00 UTC
LARGE_SIZE = 2000000  # below the 2 MiB that ganesha's memory file system keeps of each file

def large_data():
    blocks = []
    for i in range((LARGE_SIZE + 31) // 32):
        blocks.append(hashlib.sha256(i.to_bytes(4, 'little')).digest())
    return b''.join(blocks)[:LARGE_SIZE]

def write(root, path, data, mode=0o644):
    full = os.path.join(root, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, 'wb') as f:
        f.write(data)
    os.chmod(full, mode)

def main(argv):
    if len(argv) != 3:
        print('usage: content.py <directory> <owners>', file=sys.stderr)
        return 2
    root, owners = argv[1], argv[2]
    os.makedirs(root, exist_ok=True)
    if os.listdir(root):
        print(f'content.py: {root} is not empty', file=sys.stderr)
        return 1

    write(root, 'Long file name.txt', b'Hello from NFS\n')
    write(root, 'Sub Dir/inner.txt', b'Inside a folder with a long name\n')
    deep = '/'.join(f'Level {n}' for n in range(1, 9))
    write(root, f'Deep/{deep}/deep.txt', b'Eight folders down\n')
    write(root, 'large.bin', large_data())
    for n in range(1, 301):
        write(root, f'Many/Entry number {n:03}.txt', f'Entry {n}\n'.encode())
    write(root, 'Modes/read-only.txt', b'Mode 0444\n', 0o444)
    write(root, 'Modes/private.txt', b'Mode 0600\n', 0o600)
    write(root, 'Modes/script.sh', b'#!/bin/sh\necho Mode 0755\n', 0o755)
    write(root, 'Modes/group-write.txt', b'Mode 0664\n', 0o664)
    write(root, 'Modes/.hidden', b'A Unix hidden file\n')
    write(root, 'Owners/root.txt', b'Owned by root on ganesha\n')
    write(root, 'Owners/other.txt', b'Owned by user 1001, group 100, on ganesha\n')
    write(root, 'Owners/nobody.txt', b'Owned by nobody on ganesha\n')
    write(root, 'Owners/group.txt', b"In one of the user's other groups\n")
    write(root, 'Caf\u00e9 cr\u00e8me.txt', 'Un caf\u00e9 cr\u00e8me\n'.encode())
    write(root, 'Case/Name.txt', b'Mixed case\n')
    write(root, 'Case/NAME.TXT', b'Upper case\n')
    write(root, 'empty.txt', b'')
    os.makedirs(os.path.join(root, 'Empty dir'))
    os.symlink('Long file name.txt', os.path.join(root, 'link to Long file name.txt'))

    others = [g for g in os.getgroups() if g != os.getgid()]
    if others:
        os.chown(os.path.join(root, 'Owners/group.txt'), -1, others[0])
    with open(owners, 'w') as f:
        f.write('Owners/root.txt 0 0\n')
        f.write('Owners/other.txt 1001 100\n')
        f.write('Owners/nobody.txt 65534 65534\n')

    for path, dirs, files in os.walk(root, topdown=False):
        for name in files + dirs:
            os.utime(os.path.join(path, name), (TIME, TIME), follow_symlinks=False)
    os.utime(root, (TIME, TIME))
    return 0

if __name__ == '__main__':
    sys.exit(main(sys.argv))