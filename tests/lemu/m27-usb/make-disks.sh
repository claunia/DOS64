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
# Makes the disks of the USB Attached SCSI tests in the directory given, those that are missing: each with one
# partition from 1 MiB on, HELLO.TXT on the FAT ones. uas3-fat.img (256 MiB, FAT32) and uas3-exfat.img (256 MiB,
# exFAT) are the two units of the USB 3 disk, uas2-fat.img (64 MiB, FAT16) and uas2-exfat.img (64 MiB, exFAT) those
# of the USB 2 one. Delete them for fresh ones.
#
# Usage: tests/lemu/m27-usb/make-disks.sh <directory>
#
# Needs sfdisk, mtools and exfatprogs' mkfs.exfat.

set -euo pipefail

dir="${1:?usage: make-disks.sh <directory>}"

# A disk of <size> MiB with one partition of <type> from 1 MiB on.
partitioned()
{
    truncate -s "$2M" "$1"
    echo "start=2048, type=$3" | sfdisk -q "$1"
}

fat()
{
    local image="$dir/$1"

    [ -f "$image" ] && return

    partitioned "$image" "$2" "$3"
    # shellcheck disable=SC2086
    mformat -i "$image@@1M" $4 -T $((($2 - 1) * 2048)) -h 16 -s 63 -v "$5" ::
    printf 'Hello from %s\r\n' "$5" | mcopy -i "$image@@1M" - ::/HELLO.TXT
}

exfat()
{
    local image="$dir/$1" part="$dir/$1.part"

    [ -f "$image" ] && return

    partitioned "$image" "$2" 7
    truncate -s "$(($2 - 1))M" "$part"
    mkfs.exfat -q -L "$3" "$part"
    dd if="$part" of="$image" bs=1M seek=1 conv=notrunc,sparse status=none
    rm -f "$part"
}

fat uas3-fat.img 256 c -F UAS3FAT
exfat uas3-exfat.img 256 UAS3EXFAT
fat uas2-fat.img 64 6 "" UAS2FAT
exfat uas2-exfat.img 64 UAS2EXFAT