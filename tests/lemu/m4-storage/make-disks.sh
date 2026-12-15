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
# Builds the extra disks of the storage test VM in build/<preset>/lemu:
#   m4-mbr.img  64 MiB, MBR: FAT16 primary, extended partition with FAT16 and FAT32 logical partitions, and a Linux
#               partition that gets no drive letter
#   m4-gpt.img  48 MiB, GPT: EFI System, basic data and Linux partitions
# The DOS partitions are formatted, each with its own volume label, so their boot sectors can be told apart.
# Needs sfdisk, sgdisk and mkfs.fat.
#
# Usage: tests/lemu/m4-storage/make-disks.sh [preset]

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
out="$root/build/${1:-uefi-debug}/lemu"

mkdir -p "$out"

mbr="$out/m4-mbr.img"
gpt="$out/m4-gpt.img"

rm -f "$mbr" "$gpt"
truncate -s 64M "$mbr"
sfdisk -q "$mbr" <<TABLE
label: dos
label-id: 0x0D05640D
$mbr""1 : start=2048, size=40960, type=6
$mbr""2 : start=43008, size=81920, type=f
$mbr""5 : start=45056, size=20480, type=e
$mbr""6 : start=67584, size=16384, type=b
$mbr""3 : start=124928, size=4096, type=83
TABLE

# mkfs.fat counts sizes in KiB and offsets in sectors.
mkfs.fat -F 16 -n MBR-PRIMARY --offset 2048 "$mbr" 20480 > /dev/null 2>&1
mkfs.fat -F 16 -n MBR-LOGIC1 --offset 45056 "$mbr" 10240 > /dev/null 2>&1
mkfs.fat -F 32 -n MBR-LOGIC2 --offset 67584 "$mbr" 8192 > /dev/null 2>&1

truncate -s 48M "$gpt"
sgdisk -n 1:2048:+8M -t 1:ef00 -c 1:EFI -n 2:0:+20M -t 2:0700 -c 2:DATA -n 3:0:+8M -t 3:8300 "$gpt" > /dev/null 2>&1
mkfs.fat -F 12 -n GPT-ESP --offset 2048 "$gpt" 8192 > /dev/null 2>&1
mkfs.fat -F 16 -n GPT-DATA --offset 18432 "$gpt" 20480 > /dev/null 2>&1

echo "$mbr"
echo "$gpt"