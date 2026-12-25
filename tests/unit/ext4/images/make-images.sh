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
# Builds the ext2, ext3 and ext4 test images with mke2fs and debugfs, so that the reader is checked against what
# Linux's own tools write. Every image holds the files make_content puts in it; the dirty ones also have transactions in
# their journal that were never written to their places, as a disk unplugged before Linux wrote them back.
#
# Usage: make-images.sh <output directory>
# Needs mke2fs, debugfs and python3; prints "missing tools" and exits 0 without them, so the tests can be skipped.

set -euo pipefail

out="${1:?}"

for tool in mke2fs debugfs python3; do
    if ! command -v "$tool" > /dev/null; then
        echo "missing tools"
        exit 0
    fi
done

# A configuration file that does not exist: mke2fs then takes its built-in defaults, today's, and not the host's
# /etc/mke2fs.conf. The ext4 images name the features of e2fsprogs 1.47's defaults too, metadata_csum_seed and
# orphan_file, which older versions do not enable by themselves.
export MKE2FS_CONFIG=/nonexistent/mke2fs.conf
export E2FSPROGS_FAKE_TIME=1700000000

today=metadata_csum_seed,orphan_file

mkdir -p "$out"

work="$(mktemp -d)"
trap 'rm -rf "${work:?}"' EXIT

# make_content <directory> <huge>: the files of every image; a sparse 5 GiB file too when <huge> is 1.
make_content() {
    local dir="$1" huge="$2"

    mkdir -p "$dir/subdir/nested" "$dir/many" "$dir/empty"
    printf 'Hello, ext4!\n' > "$dir/hello.txt"
    printf 'A name longer than DOS ever allowed\n' > "$dir/A file with a rather long name that DOS never had.txt"
    printf 'deep\n' > "$dir/subdir/nested/deep.txt"
    printf 'UTF-8\n' > "$dir/$(printf 'Gr\xc3\xbc\xc3\x9fe.txt')"
    : > "$dir/zero.txt"

    # 2000 names: an indexed (htree) directory.
    python3 -I - "$dir/many" << 'PY'
import os, sys
for i in range(2000):
    with open(os.path.join(sys.argv[1], "file%04d.txt" % i), "w") as f:
        f.write("this is file %d\n" % i)
PY

    # 5 MiB where byte i is (i * 7) mod 251: many extents' or indirect blocks' worth.
    python3 -I -c 'import sys; sys.stdout.buffer.write(bytes((i * 7) % 251 for i in range(5 << 20)))' > "$dir/big.bin"

    # A hole between two runs of data.
    python3 -I - "$dir/sparse.bin" << 'PY'
import sys
with open(sys.argv[1], "wb") as f:
    f.write(b"S" * 4096)
    f.seek(3 << 20)
    f.write(b"E" * 4096)
PY

    if [ "$huge" = 1 ]; then
        python3 -I - "$dir/huge.bin" << 'PY'
import sys
with open(sys.argv[1], "wb") as f:
    f.seek((5 << 30) - 4096)
    f.write(b"Z" * 4096)
PY
    fi

    ln -s hello.txt "$dir/link"
    ln -s /subdir/nested "$dir/abslink"
    ln -s "subdir/nested/../nested/../../subdir/./nested/../nested/../../subdir/nested/deep.txt" "$dir/slowlink"
    ln -s loop2 "$dir/loop1"
    ln -s loop1 "$dir/loop2"

    touch -d '2001-02-03 04:05:06 UTC' "$dir/hello.txt"
}

# finish <image>: indexes the directories, as mke2fs -d does not, and gives two files times outside 1970 to 2038, which
# mke2fs -d does not copy: 2040-06-07 08:09:10.123456789, whose 32 bits of seconds are negative and whose extra epoch
# bits are 1, and 1969-07-20 20:17:40, negative.
finish() {
    e2fsck -fyD "$1" > /dev/null 2>&1 || [ $? -le 1 ]
    debugfs -w -f - "$1" > /dev/null 2>&1 << 'DEBUGFS'
sif subdir/nested/deep.txt mtime 20400607080910
sif subdir/nested/deep.txt mtime_extra 0x1D6F3455
sif zero.txt mtime 19690720201740
DEBUGFS
}

make_content "$work/plain" 0
make_content "$work/huge" 1

for image in ext2 ext3 ext4 ext4-1k inline names dirty dirty-csum dirty-1k; do
    rm -f "$out/$image.img"
done

mke2fs -q -F -t ext2 -b 1024 -L EXT2VOL -d "$work/plain" "$out/ext2.img" 24M
mke2fs -q -F -t ext3 -b 1024 -L EXT3VOL -d "$work/plain" "$out/ext3.img" 24M
mke2fs -q -F -t ext4 -O "$today" -b 4096 -L EXT4VOL -d "$work/huge" "$out/ext4.img" 32M
mke2fs -q -F -t ext4 -O "$today" -b 1024 -L EXT4SMALL -d "$work/plain" "$out/ext4-1k.img" 24M

for image in ext2 ext3 ext4 ext4-1k; do
    finish "$out/$image.img"
done

# Inline data: small files and directories kept in their inodes, some in i_block alone, some in "system.data" too.
inline="$work/inline"
mkdir -p "$inline/tiny" "$inline/small"
printf 'inline!\n' > "$inline/short.txt"
python3 -I -c 'import sys; sys.stdout.write("".join(chr(65 + i % 26) for i in range(100)))' > "$inline/longer.txt"
python3 -I -c 'import sys; sys.stdout.write("".join(chr(97 + i % 26) for i in range(3000)))' > "$inline/blocks.txt"
printf 'one\n' > "$inline/tiny/a"
for i in 1 2 3 4 5 6; do printf '%s\n' "$i" > "$inline/small/n$i"; done
ln -s short.txt "$inline/inlink"
mke2fs -q -F -t ext4 -b 4096 -I 512 -O inline_data -L INLINE -d "$inline" "$out/inline.img" 16M

# tiny's entries go on in "system.data", as Linux puts them when i_block is full: x1 to x5, links to short.txt.
short="$(debugfs -R "stat short.txt" "$out/inline.img" 2> /dev/null | sed -n 's/^Inode: \([0-9]*\).*/\1/p')"
python3 -I -c '
import struct, sys
out = b""
for i in range(1, 6):
    name = b"x%d" % i
    out += struct.pack("<IHBB", int(sys.argv[1]), 12, len(name), 1) + name.ljust(4, b"\0")
sys.stdout.buffer.write(out)' "$short" > "$work/entries.bin"
debugfs -w -f - "$out/inline.img" > /dev/null 2>&1 << DEBUGFS
ea_set -f $work/entries.bin tiny system.data
sif tiny size 120
sif short.txt links_count 6
DEBUGFS

# make_dirty <image> <block size> <checksums: -c or empty>: a volume whose journal holds transactions not written back.
#
#  1: journal.txt's block, now "after! " ten times, and its inode, now 14 bytes long
#  2: revoked.txt's block, "GONE", which 3 revokes: it is never replayed
#  4: torn.txt's block, "TORN", never committed: it is never replayed
make_dirty() {
    local image="$1" block="$2" checksums="$3" dir="$work/dirty"

    rm -rf "${dir:?}"
    mkdir -p "$dir"
    python3 -I -c 'import sys; sys.stdout.write("before " * 10)' > "$dir/journal.txt"
    printf 'keep' > "$dir/revoked.txt"
    printf 'intact' > "$dir/torn.txt"

    if [ "$block" = 1024 ]; then
        mke2fs -q -F -t ext3 -b 1024 -L DIRTY -d "$dir" "$image" 8M
    else
        mke2fs -q -F -t ext4 -b 4096 -L DIRTY -d "$dir" "$image" 16M
    fi

    local data revoked torn iblock ioffset
    data="$(debugfs -R "bmap journal.txt 0" "$image" 2> /dev/null)"
    revoked="$(debugfs -R "bmap revoked.txt 0" "$image" 2> /dev/null)"
    torn="$(debugfs -R "bmap torn.txt 0" "$image" 2> /dev/null)"
    read -r iblock ioffset < <(debugfs -R "imap journal.txt" "$image" 2> /dev/null |
                               sed -n 's/.*located at block \([0-9]*\), offset \(0x[0-9a-f]*\).*/\1 \2/p')

    python3 -I - "$image" "$block" "$iblock" "$ioffset" "$work" << 'PY'
import struct, sys

image, block, iblock, ioffset, work = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4], 16), sys.argv[5]

def pad(text):
    return text.ljust(block, b"\0")

open(work + "/revoked.blk", "wb").write(pad(b"GONE"))
open(work + "/torn.blk", "wb").write(pad(b"TORN"))

with open(image, "rb") as f:
    f.seek(iblock * block)
    table = bytearray(f.read(block))

struct.pack_into("<I", table, ioffset + 4, 14)
open(work + "/inode.blk", "wb").write(table)
open(work + "/first.blk", "wb").write(pad(b"after! " * 10) + table)
PY

    debugfs -w -f - "$image" > /dev/null 2>&1 << DEBUGFS
jo $checksums
jw -b $data,$iblock $work/first.blk
jc
jo $checksums
jw -b $revoked $work/revoked.blk
jc
jo $checksums
jw -r $revoked
jc
jo $checksums
jw -b $torn -c $work/torn.blk
jc
DEBUGFS
}

# Names as Linux allows them and DOS does not, for EXT4.IFS's tests: names that differ only by case, one DOS cannot
# take for its characters, one not UTF-8, one ending in a dot, hidden and read-only files, a FIFO, a link to a
# directory and one to nothing, and two long names whose aliases would be the same; and a Greek directory, whose
# aliases code page 437 makes differently from 737, with a Greek name DOS cannot take.
names="$work/names"
mkdir -p "$names/sub" "$names/Ελληνικά"
printf 'greek\n' > "$names/Ελληνικά/κείμενο.txt"
printf 'greek colon\n' > "$names/Ελληνικά/Ελλ:ά.txt"
printf 'upper\n' > "$names/README"
printf 'lower\n' > "$names/readme"
printf 'mixed\n' > "$names/ReadMe"
printf 'colon\n' > "$names/colon:name.txt"
printf 'dot\n' > "$names/trailing."
printf 'hidden\n' > "$names/.profile"
printf 'one\n' > "$names/Long File Name One.txt"
printf 'two\n' > "$names/Long File Name Two.txt"
printf 'inner\n' > "$names/sub/inner.txt"
printf 'locked\n' > "$names/readonly.txt"
chmod 444 "$names/readonly.txt"
python3 -I -c 'import os, sys; open(os.path.join(sys.argv[1].encode(), b"bad\xff.txt"), "wb").write(b"bad\n")' "$names"
mkfifo "$names/fifo"
ln -s sub "$names/dirlink"
ln -s nowhere "$names/dangling"
rm -f "$out/names.img"
mke2fs -q -F -t ext4 -L NAMES -d "$names" "$out/names.img" 8M
chmod 644 "$names/readonly.txt"

make_dirty "$out/dirty.img" 4096 ""
make_dirty "$out/dirty-csum.img" 4096 "-c"
make_dirty "$out/dirty-1k.img" 1024 ""