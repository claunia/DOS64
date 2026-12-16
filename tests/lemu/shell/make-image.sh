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
# Makes build/<preset>/lemu/shell.img, a copy of dos64.img whose AUTOEXEC.BAT runs the shell test suite, for the
# shell variant of run-vm.sh. Needs mtools.
#
# Usage: tests/lemu/shell/make-image.sh [preset]

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
build="$root/build/${1:-uefi-debug}"
image="$build/lemu/shell.img"

if [ ! -f "$build/images/dos64.img" ]; then
    echo "make-image.sh: build the ${1:-uefi-debug} preset first" >&2
    exit 1
fi

mkdir -p "$build/lemu"
cp "$build/images/dos64.img" "$image"

# The system partition starts 1 MiB into the disk.
mcopy -o -i "$image@@1M" "$root/tests/lemu/shell/AUTOEXEC.BAT" ::/AUTOEXEC.BAT
rm -f "$build/lemu/shell-com2.log"
echo "$image"