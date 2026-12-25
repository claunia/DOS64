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
# Makes the names scenario's disk with Linux's mke2fs: MBR, one partition of type 83h, ext4, label GREEK, holding
# names code page 437 cannot spell and code page 737 can (see README.md), and the files given after the output
# directory in Ελληνικά, as a program run there by its alias. Usage: mkdisk.sh <output directory> [file...]

set -euo pipefail

out="${1:?usage: mkdisk.sh <output directory> [file...]}"
shift
export MKE2FS_CONFIG=/nonexistent/mke2fs.conf
export E2FSPROGS_FAKE_TIME=1766664000  # 2025-12-25 12:00 UTC

work="$(mktemp -d)"
trap 'rm -rf "${work:?}"' EXIT

tree="$work/tree"
mkdir -p "$tree/Ελληνικά"
printf 'Hello from Greek\r\n' > "$tree/Αλφα.txt"
printf 'Beta inside\r\n' > "$tree/Ελληνικά/Βήτα.txt"
printf 'Plain\r\n' > "$tree/Plain.txt"
[ $# -eq 0 ] || cp "$@" "$tree/Ελληνικά/"
find "$tree" -exec touch -d '2026-12-25 12:00:00 UTC' {} +

mke2fs -q -F -t ext4 -L GREEK -d "$tree" "$work/ext4.fs" 15M
rm -f "$out/m31-aliasnames-greek.img"
truncate -s 16M "$out/m31-aliasnames-greek.img"
dd if="$work/ext4.fs" of="$out/m31-aliasnames-greek.img" bs=1M seek=1 conv=notrunc status=none
echo 'start=2048, type=83' | sfdisk -q --label dos "$out/m31-aliasnames-greek.img"
echo "$out/m31-aliasnames-greek.img"