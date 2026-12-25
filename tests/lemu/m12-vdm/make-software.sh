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
# Builds the disk of the games the tester supplies, build/<preset>/lemu/m12-software.img (64 MiB, one FAT16
# partition, label SOFTWARE), from their own copies in $DOS64_TEST_SOFTWARE (see docs/TESTING.md). Each game is a
# directory there, found whatever its case, and copied whole into a directory of the same name on the disk:
#   MONKEY  The Secret of Monkey Island, installed (MONKEY.EXE)
#   DUNE2   Dune II, installed and set up (DUNE2.EXE)
# A game that is missing is skipped and named. The disk stays in the build directory: it is never committed,
# published or put on DOS64's images, and the originals are never written to. Needs sfdisk and mtools.
#
# Usage: DOS64_TEST_SOFTWARE=<directory> tests/lemu/m12-vdm/make-software.sh [preset]

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
out="$root/build/${1:-uefi-debug}/lemu"
disk="$out/m12-software.img"
software="${DOS64_TEST_SOFTWARE:-}"

if [ -z "$software" ] || [ ! -d "$software" ]; then
    echo "DOS64_TEST_SOFTWARE does not name a directory: every game scenario is skipped" >&2
    exit 1
fi

mkdir -p "$out"
rm -f "$disk"
truncate -s 64M "$disk"
echo 'start=2048, type=6' | sfdisk -q "$disk"
mformat -i "$disk@@1M" -T 129024 -h 16 -s 63 -v SOFTWARE ::

found=0

for game in MONKEY:MONKEY.EXE DUNE2:DUNE2.EXE; do
    name="${game%%:*}"
    program="${game#*:}"
    source="$(find "$software" -mindepth 1 -maxdepth 1 -type d -iname "$name" -print -quit)"

    if [ -z "$source" ] || [ -z "$(find "$source" -maxdepth 1 -type f -iname "$program" -print -quit)" ]; then
        echo "skipped: $name (no $name directory with $program in $software)"
        continue
    fi

    mmd -i "$disk@@1M" "::/$name"
    mcopy -s -i "$disk@@1M" "$source"/* "::/$name/"
    echo "copied: $name"
    found=$((found + 1))
done

if [ "$found" -eq 0 ]; then
    rm -f "$disk"
    echo "no game found: every game scenario is skipped" >&2
    exit 1
fi

echo "$disk"