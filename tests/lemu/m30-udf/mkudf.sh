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
# Makes the m30-udf scenario's media in a directory: a CD-ROM of UDF 2.01 and a hard disk of UDF 2.01 in 512-byte
# blocks over the whole disk, without a partition table, both made by mkudffs and filled by Linux's UDF driver through
# udisks, and a bridge disc of ISO 9660 and UDF 1.02 together, made by mkisofs; each holds content.py's files.
#
# Usage: tests/lemu/m30-udf/mkudf.sh <directory>

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
udfimage="$here/../../unit/udf/images/udfimage.py"
out="$1"
work="$(mktemp -d)"
loop=""

cleanup() {
    if [ -n "$loop" ]; then
        udisksctl unmount --no-user-interaction -b "$loop" > /dev/null 2>&1 || true
        udisksctl loop-delete --no-user-interaction -b "$loop" > /dev/null 2>&1 || true
    fi

    rm -rf "$work"
}
trap cleanup EXIT

python3 -I "$here/content.py" "$work/content"

# Fills a UDF image with the content through Linux's UDF driver.
fill() {
    local image="$1"

    loop="$(udisksctl loop-setup --no-user-interaction -f "$image" | sed -n 's/.* as \(\/dev\/loop[0-9]*\)\.$/\1/p')"
    local mount
    mount="$(udisksctl mount --no-user-interaction -b "$loop" | sed -n 's/^Mounted .* at \(.*\)$/\1/p')"
    cp -r --preserve=timestamps "$work/content/." "$mount/"
    sync

    # The desktop may still be looking at the new volume for a while.
    local tries=0
    until udisksctl unmount --no-user-interaction -b "$loop" > /dev/null 2>&1; do
        tries=$((tries + 1))
        [ "$tries" -lt 30 ] || { echo "cannot unmount $loop" >&2; exit 1; }
        sleep 1
    done
    udisksctl loop-delete --no-user-interaction -b "$loop" > /dev/null
    loop=""
}

mkdir -p "$out"
rm -f "$out/m30-udf-cd.iso" "$out/m30-udf-hd.img" "$out/m30-udf-bridge.iso"

# A CD-ROM's partition is read-only, which Linux mounts read-only: it is overwritable while it is filled.
mkudffs --media-type=cd --label=DOS64UDFCD --uuid=0123456789abcdef --new-file "$out/m30-udf-cd.iso" 8192 > /dev/null
python3 -I "$udfimage" access "$out/m30-udf-cd.iso" 4
fill "$out/m30-udf-cd.iso"
python3 -I "$udfimage" access "$out/m30-udf-cd.iso" 1

mkudffs --media-type=hd --label=DOS64UDFHD --uuid=0011223344556677 --new-file "$out/m30-udf-hd.img" 65536 > /dev/null
fill "$out/m30-udf-hd.img"

mkisofs -quiet -udf -J -R -V DOS64BRIDGE -o "$out/m30-udf-bridge.iso" "$work/content"

ls -l "$out/m30-udf-cd.iso" "$out/m30-udf-hd.img" "$out/m30-udf-bridge.iso"