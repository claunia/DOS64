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
# Builds the images of the filesystem test VMs in build/<preset>/lemu, with the host tool mkimage, from the staged
# files of the build plus files with long names:
#   Long File Name.txt, naïve café.txt, LongNameWithoutSpaces.txt, Directory With A Long Name/inside.txt
# The images:
#   m5-floppy.img  1.44 MB FAT12 floppy, with the loader and the kernel without their debugging information
#   m5-fat16.img   disk with a FAT16 system partition and an EFI System partition
#   m5-fat32.img   disk with a FAT32 system partition and an EFI System partition
#   m5-exfat.img   disk with an 8 MiB FAT EFI System partition for the loader, exFAT partition for the rest
#   m5.iso         ISO9660 CD with Joliet and Rock Ridge names, booting through El Torito
#
# Usage: tests/lemu/m5-filesystems/make-images.sh [preset]

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
build="$root/build/${1:-uefi-debug}"
out="$build/lemu"
mkimage="$build/host-tools/tools/mkimage/mkimage"

if [ ! -x "$mkimage" ]; then
    echo "make-images.sh: build the ${1:-uefi-debug} preset first" >&2
    exit 1
fi

mkdir -p "$out"

files="$(mktemp -d)"
trap 'rm -rf "$files"' EXIT

cp -r "$build/stage/." "$files/"
printf 'A file with a long name.\r\n' > "$files/Long File Name.txt"
printf 'Unicode name\r\n' > "$files/naïve café.txt"
printf 'A long name the debug monitor can type.\r\n' > "$files/LongNameWithoutSpaces.txt"
mkdir "$files/Directory With A Long Name"
printf 'Inside.\r\n' > "$files/Directory With A Long Name/inside.txt"

# The floppy holds what fits on it: the loader and the kernel, stripped of their debugging information, which is more
# than half of their size, and the files with long names.
floppy="$(mktemp -d)"
trap 'rm -rf "$files" "$floppy"' EXIT
cp -r "$files/Long File Name.txt" "$files/naïve café.txt" "$files/LongNameWithoutSpaces.txt" \
    "$files/Directory With A Long Name" "$floppy/"
mkdir -p "$floppy/EFI/BOOT"
"${LLVM_OBJCOPY:-llvm-objcopy}" --strip-debug "$files/EFI/BOOT/BOOTX64.EFI" "$floppy/EFI/BOOT/BOOTX64.EFI"
"${LLVM_OBJCOPY:-llvm-objcopy}" --strip-debug "$files/DOS64.SYS" "$floppy/DOS64.SYS"

"$mkimage" floppy --output "$out/m5-floppy.img" --root "$floppy" --label M5FLOPPY
"$mkimage" disk --output "$out/m5-fat16.img" --root "$files" --fs fat16 --label M5FAT16
"$mkimage" disk --output "$out/m5-fat32.img" --root "$files" --fs fat32 --label M5FAT32
"$mkimage" disk --output "$out/m5-exfat.img" --root "$files" --fs exfat --label M5EXFAT
"$mkimage" iso --output "$out/m5.iso" --root "$files" --label M5CD