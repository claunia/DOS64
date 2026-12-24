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
# Builds the UDF test images, *.img.xz: volumes mkudffs makes for the media and UDF revisions it knows, given
# content by Linux's UDF driver where it writes them, and by udfimage.py where it does not. Needs mkudffs (udftools),
# udisksctl (udisks mounts loop devices for the desktop user), python3 and xz.
#
#   hd-*        a hard disk, 512-byte blocks, UDF 1.02, 1.50 and 2.01, written by Linux
#   hd4k-201    a hard disk, 4096-byte blocks, UDF 2.01, written by Linux
#   cd-102      a CD, UDF 1.02, its partition read-only: written by Linux while overwritable
#   dvd-*       a DVD, UDF 1.50 and 2.01, the same way
#   cdrw-*      a CD-RW, a sparable partition, UDF 1.50 and 2.01, written by Linux, a packet of BIG.BIN then moved to
#               the spare area
#   cdr-*       a CD-R written once with its VAT, UDF 1.50, 2.01 (the VAT in blocks of its own) and 2.50
#   dvdr-260    a DVD-R written once, UDF 2.60, with its VAT
#   bdr-250     a BD-R written once, UDF 2.50, with its VAT
#   meta-250    dvd-201 with its metadata moved into a Metadata File of several extents, as UDF 2.50
#   meta-260    hd4k-201 the same way, as UDF 2.60
#
# Usage: make-udf-images.sh

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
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

# Makes an image with mkudffs, then has Linux write the content into it.
written() {
    local name="$1" media="$2" revision="$3" blocks="$4" access="${5:-}" size="${6:-}"
    local image="$work/$name.img"

    mkudffs --media-type="$media" --udfrev="$revision" ${size:+--blocksize="$size"} --label=DOS64UDF \
        --uuid=0123456789abcdef --new-file "$image" "$blocks" > /dev/null

    # Linux mounts a read-only partition read-only: it is overwritable while being written.
    if [ -n "$access" ]; then
        python3 -I "$here/udfimage.py" access "$image" 4
    fi

    loop="$(udisksctl loop-setup --no-user-interaction -f "$image" | sed -n 's/.* as \(\/dev\/loop[0-9]*\)\.$/\1/p')"
    local mount
    mount="$(udisksctl mount --no-user-interaction -b "$loop" | sed -n 's/^Mounted .* at \(.*\)$/\1/p')"
    python3 -I "$here/udfimage.py" populate "$mount"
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

    if [ -n "$access" ]; then
        python3 -I "$here/udfimage.py" access "$image" "$access"
    fi
}

# Makes a disc written once with mkudffs, then adds the content and a new VAT.
written_once() {
    local name="$1" media="$2" revision="$3"
    shift 3

    mkudffs --media-type="$media" --udfrev="$revision" --label=DOS64UDF --uuid=0123456789abcdef \
        --new-file "$work/$name.img" 8192 > /dev/null
    python3 -I "$here/udfimage.py" vat "$work/$name.img" "$@"
}

written hd-102 hd 1.02 16384
written hd-150 hd 1.50 16384
written hd-201 hd 2.01 16384
written hd4k-201 hd 2.01 2048 "" 4096
written cd-102 cd 1.02 4096 1
written dvd-150 dvd 1.50 4096 1
written dvd-201 dvd 2.01 4096 1
written cdrw-150 cdrw 1.50 6144
written cdrw-201 cdrw 2.01 6144
python3 -I "$here/udfimage.py" spare "$work/cdrw-150.img"
python3 -I "$here/udfimage.py" spare "$work/cdrw-201.img"

written_once cdr-150 cdr 1.50
written_once cdr-201 cdr 2.01 blocks
written_once cdr-250 cdr 2.50
written_once dvdr-260 dvdr 2.60
written_once bdr-250 bdr 2.50

cp "$work/dvd-201.img" "$work/meta-250.img"
python3 -I "$here/udfimage.py" metadata "$work/meta-250.img" 0x0250
cp "$work/hd4k-201.img" "$work/meta-260.img"
python3 -I "$here/udfimage.py" metadata "$work/meta-260.img" 0x0260

for image in "$work"/*.img; do
    xz -9 -c "$image" > "$here/$(basename "$image").xz"
done