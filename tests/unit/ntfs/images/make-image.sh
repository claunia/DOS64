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
# Makes ntfs.img.xz, the NTFS volume the reader's tests read: mkntfs formats it, and mkntfsimg writes the files of
# content.h into it. The image is kept compressed in the repository, so the tests need neither tool; run this only to
# change what it holds.
#
# Usage: make-image.sh
# Needs mkntfs and the headers and static library of libntfs-3g (NTFS3G, a build of ntfs-3g's source tree with its
# config.h) and of wimlib (WIMLIB, the prefix it was installed to), a C compiler and xz.

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
: "${NTFS3G:?set NTFS3G to a built ntfs-3g source tree}"
: "${WIMLIB:?set WIMLIB to the prefix wimlib was installed to}"
mkntfs="${MKNTFS:-mkntfs}"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

cc -O1 -o "$work/mkntfsimg" "$here/mkntfsimg.c" -I"$NTFS3G" -I"$NTFS3G/include" -I"$WIMLIB/include" -DHAVE_CONFIG_H \
    "$NTFS3G/libntfs-3g/.libs/libntfs-3g.a" "$WIMLIB/lib/libwim.a" -lpthread

# 16 MiB, 512-byte sectors and 4 KiB clusters, the cluster size NTFS compresses files with.
truncate -s 16M "$work/ntfs.img"
"$mkntfs" -q -F -f -s 512 -c 4096 -L DOS64NTFS -T "$work/ntfs.img"
"$work/mkntfsimg" "$work/ntfs.img"
xz -9e -c "$work/ntfs.img" > "$here/ntfs.img.xz"