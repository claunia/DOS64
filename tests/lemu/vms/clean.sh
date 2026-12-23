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
# Deletes what the LEMU scenarios leave in build/<preset>/lemu, the folder of run-vm.sh's VMs and of the disks the
# scenarios make.
#
# Usage: tests/lemu/vms/clean.sh <name>...
#        tests/lemu/vms/clean.sh --all
#
# With names, deletes each file or folder of that name in build/<preset>/lemu, as a scenario's last step does once the
# scenario has passed: the disks it made, the copies of disks it changed, and its own folders. A name is relative to
# the folder, or a path in it; a quoted pattern, such as 'nvme-ns*.img', names every file it matches, and a name that
# matches nothing is skipped. The serial logs stay: a folder named keeps its *.log files, so the last run's logs can
# still be read, and as QEMU writes each log anew on every run, they do not grow. A log is deleted only when named.
# A scenario that fails deletes nothing, so that its disks can be examined.
#
# With --all, empties build/<preset>/lemu: every disk, log and copy of the UEFI variables of every scenario and variant.
#
# A file that a running program, such as a VM, holds open is never deleted: it is named, and the script returns 1.
#
# Environment:
#   PRESET  build preset whose folder to clean (default: uefi-debug)

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
state="$(realpath -m "$root/build/${PRESET:-uefi-debug}/lemu")"

if [ $# -eq 0 ]; then
    sed -n '20,38p' "$0"
    exit 2
fi

[ -d "$state" ] || exit 0

# The files in the folder that running programs hold open, read from their descriptors at once.
declare -A open=()

while IFS= read -r file; do
    open["$file"]=1
done < <(find /proc/[0-9]*/fd -maxdepth 1 -type l -lname "$state/*" -printf '%l\n' 2>/dev/null || true)

busy=0

# Deletes the file @p 1 unless a running program holds it open.
remove()
{
    if [ -n "${open[$1]:-}" ]; then
        echo "clean.sh: $1 is in use, kept" >&2
        busy=1
        return
    fi

    rm -f -- "$1"
}

# Deletes what the folder @p 1 holds, but its logs when @p 2 is "keep-logs", then its empty folders.
remove_folder()
{
    local file
    local keep=()

    [ "$2" = keep-logs ] && keep=(! -name '*.log')

    while IFS= read -r -d '' file; do
        remove "$file"
    done < <(find "$1" -mindepth 1 ! -type d "${keep[@]}" -print0)

    find "$1" -mindepth 1 -depth -type d -empty -delete
    [ "$1" = "$state" ] || rmdir --ignore-fail-on-non-empty -- "$1"
}

if [ "$1" = --all ]; then
    remove_folder "$state" all
    exit "$busy"
fi

shopt -s nullglob

for name in "$@"; do
    case "$name" in
        /*) pattern="$name" ;;
        *) pattern="$state/$name" ;;
    esac

    # The pattern is expanded, but not split at blanks.
    IFS=
    # shellcheck disable=SC2206
    matches=($pattern)
    unset IFS

    for match in "${matches[@]}"; do
        path="$(realpath -m -- "$match")"

        case "$path" in
            "$state"/*) ;;
            *)
                echo "clean.sh: $match is not in $state" >&2
                exit 2
                ;;
        esac

        if [ -d "$path" ]; then
            remove_folder "$path" keep-logs
        else
            remove "$path"
        fi
    done
done

exit "$busy"