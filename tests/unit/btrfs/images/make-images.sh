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
# Builds the btrfs test images with mkfs.btrfs, so the tests check DOS64's reader against what btrfs-progs writes:
#   plain.img                  content.sh's files, uncompressed, with 4 KiB nodes so that its trees are deep
#   zlib.img, lzo.img,         the same files compressed with each of btrfs's algorithms
#   zstd.img
#   subvol.img                 subvolumes: top.txt and plain/p.txt at the top level, the default subvolume @ with
#                              inside.txt and the subvolume nested/ holding n.txt, and the subvolume @home with home.txt
# and unpacks the volumes over several devices that make-raid-images.sh made, which need root to fill, from
# raid.img.xz: raid0-N.img (2 devices), raid1-N.img (2), raid10-N.img (4), raid5-N.img (3) and raid6-N.img (4).
#
# Usage: make-images.sh <output directory>
# Needs mkfs.btrfs 6.3 or later, for --subvol and --compress; prints "missing tools" and exits 0 without it, so the
# tests can be skipped.

set -euo pipefail

out="$1"
here="$(dirname "$0")"

if ! command -v mkfs.btrfs > /dev/null || [[ "$(mkfs.btrfs --help 2>&1)" != *--compress* ]]; then
    echo "missing tools"
    exit 0
fi

mkdir -p "$out"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

source "$here/content.sh"
mkdir "$work/content"
make_content "$work/content"

make_image() {
    local image="$1"
    shift

    rm -f "$image"
    truncate -s 256M "$image"
    mkfs.btrfs -q -f -L DOS64BTRFS "$@" "$image" > /dev/null
}

make_image "$out/plain.img" --nodesize 4096 --rootdir "$work/content"

for algorithm in zlib lzo zstd; do
    make_image "$out/$algorithm.img" --compress "$algorithm" --rootdir "$work/content"
done

mkdir -p "$work/subvol/@/nested" "$work/subvol/@home" "$work/subvol/plain"
printf 'Top.\n' > "$work/subvol/top.txt"
printf 'Plain.\n' > "$work/subvol/plain/p.txt"
printf 'Inside.\n' > "$work/subvol/@/inside.txt"
printf 'Nested.\n' > "$work/subvol/@/nested/n.txt"
printf 'Home.\n' > "$work/subvol/@home/home.txt"
make_image "$out/subvol.img" --rootdir "$work/subvol" --subvol default:@ --subvol rw:@home --subvol rw:@/nested

# The volumes over several devices: raid.img.xz holds their devices one after the other, 128 MiB each. Blocks of
# zeros are skipped, so that the files are sparse.
python3 - "$here/raid.img.xz" "$out" << 'PY'
import lzma, os, sys

devices = [("raid0", 2), ("raid1", 2), ("raid10", 4), ("raid5", 3), ("raid6", 4)]
size = 128 * 2**20
block = 64 * 1024
zero = bytes(block)

with lzma.open(sys.argv[1]) as packed:
    for name, count in devices:
        for n in range(1, count + 1):
            path = os.path.join(sys.argv[2], "%s-%d.img" % (name, n))
            with open(path, "wb") as image:
                for at in range(0, size, block):
                    data = packed.read(block)
                    if data != zero:
                        image.seek(at)
                        image.write(data)
                image.truncate(size)
PY