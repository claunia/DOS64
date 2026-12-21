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
# Makes a FAT disk of DOS64 for the tests that put files on it from the host, with mtools, which reads FAT and not the
# USB image's exFAT: every package installed, as on the USB image, but without its start-up menu and its repository.
# The system partition starts 1 MiB into the disk, so that mtools reaches it as <disk>@@1M. Extra arguments go to
# mkimage, such as --fs fat16 or --size 1024; the disk is otherwise as large as its files need, with room to spare.
#
# Usage: tests/lemu/vms/make-disk.sh <output> [mkimage arguments...]
#
# Environment:
#   PRESET  build preset whose packages to use (default: uefi-debug)

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
build="$root/build/${PRESET:-uefi-debug}"
mkimage="$build/host-tools/tools/mkimage/mkimage"

if [ $# -lt 1 ]; then
    sed -n '20,29p' "$0"
    exit 2
fi

output="$1"
shift

if [ ! -x "$mkimage" ] || [ ! -d "$build/stage-live" ]; then
    echo "make-disk.sh: build the images of the ${PRESET:-uefi-debug} preset first" >&2
    exit 1
fi

"$mkimage" disk --output "$output" --root "$build/stage-live" --label DOS64 "$@"
echo "$output"