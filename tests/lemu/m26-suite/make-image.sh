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
# Makes build/<preset>/lemu/rbsuite.img, a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh with RBASIC's suite of
# programs, tests/unit/rbasic/programs, in C:\RBSUITE\EXE and C:\RBSUITE\EXED (the first without the programs only
# /D stops), and an AUTOEXEC.BAT that compiles and runs them all, then powers off. Needs mtools.
#
# Usage: tests/lemu/m26-suite/make-image.sh [preset]

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
build="$root/build/${1:-uefi-debug}"
image="$build/lemu/rbsuite.img"
here="$root/tests/lemu/m26-suite"
programs="$root/tests/unit/rbasic/programs"

mkdir -p "$build/lemu"
PRESET="${1:-uefi-debug}" "$root/tests/lemu/vms/make-disk.sh" "$image" >/dev/null

mmd -i "$image@@1M" ::/RBSUITE ::/RBSUITE/EXE ::/RBSUITE/EXED
mcopy -o -i "$image@@1M" "$here/RBSUITE.BAT" "$here/RUNONE.BAT" "$here/SAVESCR.BAS" ::/RBSUITE/
mcopy -o -i "$image@@1M" "$programs"/*.BAS ::/RBSUITE/EXED/
# Without /D, the programs whose errors only /D catches are left out, as the unit tests leave them: they would run on
# past the error, some for ever.
for program in "$programs"/*.BAS; do
    if ! grep -q -e "Overflow" -e "Subscript out of range" -e "Out of stack space" "${program%.BAS}.OUT"; then
        mcopy -o -i "$image@@1M" "$program" ::/RBSUITE/EXE/
    fi
done
mcopy -o -i "$image@@1M" "$here/AUTOEXEC.BAT" ::/AUTOEXEC.BAT
echo "$image"