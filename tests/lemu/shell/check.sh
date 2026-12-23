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
# Compares the transcript the shell test suite sent to COM2 with expected.txt; prints the differences, if any. When they
# are the same, deletes shell.img from the log's folder, build/<preset>/lemu; when they differ, it stays to be examined.
#
# Usage: tests/lemu/shell/check.sh [com2 log]   (default: build/uefi-debug/lemu/shell-com2.log)

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
log="${1:-$root/build/uefi-debug/lemu/shell-com2.log}"

if ! grep -q -- '---- SHELL END' "$log" 2>/dev/null; then
    echo "check.sh: $log has no complete transcript" >&2
    exit 2
fi

# The lines between the markers, without the CRs DOS64 ends them with. expected.txt has no final newline, as the
# project's files have none.
if diff -u <(cat "$root/tests/lemu/shell/expected.txt"; echo) \
    <(tr -d '\r' < "$log" | sed -n '/^---- SHELL BEGIN$/,/^---- SHELL END$/p' | sed '1d;$d'); then
    echo "PASS shell"

    # The suite passed: shell.img goes, the logs stay (see tests/lemu/vms/clean.sh).
    dir="$(cd "$(dirname "$log")" && pwd -P)"

    case "$dir" in
        "$root"/build/*/lemu) PRESET="$(basename "$(dirname "$dir")")" "$root/tests/lemu/vms/clean.sh" shell.img ;;
    esac
else
    echo "FAIL shell"
    exit 1
fi