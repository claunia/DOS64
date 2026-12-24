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
# Makes raid.img.xz, the btrfs volumes over several devices that make-images.sh unpacks for the tests: one volume
# for each of RAID 0 (2 devices), RAID 1 (2), RAID 10 (4), RAID 5 (3) and RAID 6 (4), data and metadata alike, each
# device 128 MiB, holding
#   hello.txt     "Hello from btrfs RAID!\n"
#   stripes.bin   1 MiB, sector s of which (512 bytes) is "S" and s in six hexadecimal digits and "\n", 64 times
# so that a stripe read from the wrong device or offset shows. mkfs.btrfs cannot fill a volume over several devices,
# so they are mounted: this needs root, through sudo, and is only run again when the images are to change.
#
# Usage: make-raid-images.sh <raid.img.xz to write>

set -euo pipefail

out="$(realpath "$1")"
work="$(mktemp -d)"
loops=()

cleanup() {
    mountpoint -q "$work/mnt" && sudo umount "$work/mnt"
    for loop in "${loops[@]}"; do sudo losetup -d "$loop"; done
    rm -rf "$work"
}
trap cleanup EXIT

mkdir "$work/mnt"
python3 -c '
import sys
sys.stdout.buffer.write(b"".join(("S%06x\n" % s).encode() * 64 for s in range(2048)))' > "$work/stripes.bin"
printf 'Hello from btrfs RAID!\n' > "$work/hello.txt"

images=()

for spec in raid0:2 raid1:2 raid10:4 raid5:3 raid6:4; do
    name="${spec%:*}"
    count="${spec#*:}"
    devices=()

    for n in $(seq 1 "$count"); do
        truncate -s 128M "$work/$name-$n.img"
        devices+=("$work/$name-$n.img")
    done

    mkfs.btrfs -q -f -L "$name" -d "$name" -m "$name" "${devices[@]}" > /dev/null 2>&1

    loops=()
    for device in "${devices[@]}"; do
        loops+=("$(sudo losetup -f --show "$device")")
    done

    options="$(printf 'device=%s,' "${loops[@]}")"
    sudo mount -t btrfs -o "${options%,}" "${loops[0]}" "$work/mnt"
    sudo cp "$work/hello.txt" "$work/stripes.bin" "$work/mnt/"
    sudo umount "$work/mnt"

    for loop in "${loops[@]}"; do sudo losetup -d "$loop"; done
    loops=()
    images+=("${devices[@]}")
done

cat "${images[@]}" | xz -9e > "$out"