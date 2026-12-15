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
# Builds exfat.img.xz, the exFAT test image, with the exFAT driver of the Linux kernel: mkfs.exfat cannot add files and
# no other tool writes exFAT without mounting it, so the image is kept in the repository. Run this again only to
# change it. Needs mkfs.exfat, udisksctl (udisks mounts loop devices for the desktop user) and xz.
#
# Besides the content.sh files, the image holds:
#   FRAG1.BIN, FRAG2.BIN    200000 bytes each, byte i of FRAGn is (i * 13 + n) mod 256, written in turns so that
#                           their clusters interleave and need FAT chains
#   GROWN.BIN               "Grown" then zeros up to 20000 bytes, extended with truncate after the first 5 bytes
#
# Usage: make-exfat-image.sh

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
image="$work/exfat.img"
loop=""

cleanup() {
    if [ -n "$loop" ]; then
        udisksctl unmount --no-user-interaction -b "$loop" > /dev/null 2>&1 || true
        udisksctl loop-delete --no-user-interaction -b "$loop" > /dev/null 2>&1 || true
    fi

    rm -rf "$work"
}
trap cleanup EXIT

truncate -s 8M "$image"
mkfs.exfat -q -P none -c 4K -L DOS64EX "$image"

loop="$(udisksctl loop-setup --no-user-interaction -f "$image" | sed -n 's/.* as \(\/dev\/loop[0-9]*\)\.$/\1/p')"
mount="$(udisksctl mount --no-user-interaction -b "$loop" | sed -n 's/^Mounted .* at \(.*\)$/\1/p')"

source "$here/content.sh"
make_content "$mount"

python3 - "$mount" << 'PY'
import os, sys

first = open(os.path.join(sys.argv[1], "FRAG1.BIN"), "wb", buffering=0)
second = open(os.path.join(sys.argv[1], "FRAG2.BIN"), "wb", buffering=0)

for start in range(0, 200000, 4096):
    for n, f in ((1, first), (2, second)):
        f.write(bytes((i * 13 + n) % 256 for i in range(start, min(start + 4096, 200000))))
        os.fsync(f.fileno())

first.close()
second.close()
PY

printf 'Grown' > "$mount/GROWN.BIN"
sync
truncate -s 20000 "$mount/GROWN.BIN"
sync

udisksctl unmount --no-user-interaction -b "$loop" > /dev/null
udisksctl loop-delete --no-user-interaction -b "$loop" > /dev/null
loop=""

fsck.exfat -n "$image" > /dev/null
xz -9 -c "$image" > "$here/exfat.img.xz"