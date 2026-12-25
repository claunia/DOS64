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
# Checks source files against the DOS64 coding style:
#  - C and C++ files must match .clang-format.
#  - No file may end with a newline.
#  - No file may contain more than one consecutive blank line.
#  - No line may be longer than 120 characters, but the upstream lines that a patch keeps or removes, and the VDM's
#    settings as VDM /SETTINGS lists them.
#
# Usage: tools/check-format.sh [--fix] [--all | <files>...]
#   With no files, checks the files changed against HEAD, including untracked ones.
#   --all    checks every tracked file.
#   --fix    applies clang-format and removes final newlines instead of only reporting them.

set -euo pipefail

cd "$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"

fix=0
all=0
files=()

for arg in "$@"; do
    case "$arg" in
        --fix) fix=1 ;;
        --all) all=1 ;;
        -h | --help)
            sed -n '20,29p' "$0"
            exit 0
            ;;
        *) files+=("$arg") ;;
    esac
done

if [ ${#files[@]} -eq 0 ]; then
    if [ $all -eq 1 ]; then
        mapfile -t files < <(git ls-files)
    else
        mapfile -t files < <({
            git diff --name-only HEAD
            git ls-files --others --exclude-standard
        } | sort -u)
    fi
fi

status=0

report() {
    echo "$1: $2"
    status=1
}

for file in "${files[@]}"; do
    case "$file" in
        third_party/* | LICENSE | */COPYING | */LICENSE.TXT | .gitmodules) continue ;;
    esac

    [ -f "$file" ] || continue

    # Skip binary files.
    if ! grep -Iq . "$file" 2>/dev/null && [ -s "$file" ]; then
        continue
    fi

    case "$file" in
        *.c | *.h | *.cpp | *.hpp)
            if [ $fix -eq 1 ]; then
                clang-format -i "$file"
            elif ! clang-format --dry-run -Werror "$file" 2>/dev/null; then
                report "$file" "does not match .clang-format (run with --fix)"
            fi
            ;;
    esac

    # ninja reads a build file's last line only when a newline ends it.
    case "$file" in
        *.ninja) needs_newline=1 ;;
        *) needs_newline=0 ;;
    esac

    if [ $needs_newline -eq 1 ]; then
        if [ -s "$file" ] && [ "$(tail -c1 "$file" | od -An -tx1 | tr -d ' ')" != "0a" ]; then
            if [ $fix -eq 1 ]; then
                printf '\n' >>"$file"
            else
                report "$file" "does not end with a newline, which ninja needs"
            fi
        fi
    elif [ -s "$file" ] && [ "$(tail -c1 "$file" | od -An -tx1 | tr -d ' ')" = "0a" ]; then
        if [ $fix -eq 1 ]; then
            truncate -s -1 "$file"
        else
            report "$file" "ends with a newline"
        fi
    fi

    # In a patch, the lines it keeps or removes are upstream's, whatever their length: only its own are checked. The
    # listing of the VDM's settings has one line a setting, as VDM /SETTINGS writes it, with DOSBox Staging's help.
    # The kernel logs attached to known bugs (docs/bugs/*-klog.txt) are kept as DOS64 wrote them.
    patch=0
    listing=0
    case "$file" in
        *.patch) patch=1 ;;
        tools/vdm/settings.txt | docs/bugs/*-klog.txt) listing=1 ;;
    esac

    awk -v f="$file" -v patch=$patch -v listing=$listing '
        length > 120 && !(patch && /^[ -]/) && !listing {
            printf "%s:%d: line longer than 120 characters\n", f, FNR
            bad = 1
        }
        $0 == "" && prev_blank { printf "%s:%d: more than one consecutive blank line\n", f, FNR; bad = 1 }
        { prev_blank = ($0 == "") }
        END { exit bad }' "$file" || status=1
done

exit $status