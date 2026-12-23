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
# Copies what the suite's programs showed on DOS64 from rbsuite.img, once its VM has powered off, and compares it with
# the output QBasic 1.1 gave, tests/unit/rbasic/programs/NAME.OUT, as tests/unit/rbasic/comp_programs.cpp does on the
# host; prints a line for each program and variant, and the differences. When every program passes, deletes rbsuite.img
# and the copies, build/<preset>/lemu/rbsuite; when one fails, they stay to be examined.
#
# Usage: tests/lemu/m26-suite/check.sh [preset]

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
build="$root/build/${1:-uefi-debug}"
image="$build/lemu/rbsuite.img"
out="$build/lemu/rbsuite"

rm -rf "$out"
mkdir -p "$out"
mcopy -s -n -i "$image@@1M" ::/RBSUITE/EXE ::/RBSUITE/EXED "$out/"
python3 "$root/tests/lemu/m26-suite/check.py" "$root/tests/unit/rbasic/programs" "$out" || exit 1

# Every program gave QBasic's output: the disk and the copies go (see tests/lemu/vms/clean.sh).
PRESET="${1:-uefi-debug}" "$root/tests/lemu/vms/clean.sh" rbsuite.img rbsuite