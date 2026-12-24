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
# What make-udf-images.sh does to the UDF images mkudffs makes, beyond what Linux's UDF driver writes into them: the
# test content, written into a mounted volume (populate); files added to a disc written once, with its VAT, which Linux
# does not write (vat); a packet of a sparable partition moved to its spare area (spare); a volume turned into one with
# a metadata partition of UDF 2.50 or 2.60, whose Metadata File has several extents, which mkudffs does not make
# (metadata); and the access type of a partition changed (access).
#
# Usage: udfimage.py populate <directory>
#        udfimage.py vat <image> [blocks]      ("blocks": the VAT in blocks of its own, not in its File Entry)
#        udfimage.py spare <image>
#        udfimage.py metadata <image> <revision, 0x0250 or 0x0260>
#        udfimage.py access <image> <access type>

import os
import struct
import sys

# The time README.TXT is given: 2021-06-15 12:34:56 UTC.
README_TIME = 1623760496

def pattern(length, seed):
    """Bytes that tell where they are in a file: byte i is (i * seed + i / 251) mod 256."""
    return bytes((i * seed + i // 251) & 0xFF for i in range(length))

def content():
    """The test content: (path, data), data None for a directory, in the order they are made."""
    entries = [
        ("README.TXT", b"DOS64 UDF test volume.\r\n"),
        ("A long file name with spaces, for the UDF reader of DOS64.txt", pattern(3000, 3)),
        ("\u00d1and\u00fa.txt", b"Latin-1 name.\r\n"),
        ("\u65e5\u672c\u8a9e\u306e\u30d5\u30a1\u30a4\u30eb.txt", b"Unicode name.\r\n"),
        ("Emoji \U0001f600.txt", b"Surrogate pair.\r\n"),
        ("EMPTY.TXT", b""),
        ("BIG.BIN", pattern(1500000, 7)),
        ("Dir One", None),
        ("Dir One/Dir Two", None),
        ("Dir One/Dir Two/Deep file.txt", b"Three levels down.\r\n"),
        ("MANY", None),
    ]
    for n in range(1, 301):
        entries.append(("MANY/Entry number %04d of many.txt" % n, b"%d\r\n" % n))
    return entries

def frag_data(n):
    return bytes((i * 13 + n) % 256 for i in range(200000))

def populate(root):
    """Writes the content into a mounted volume, FRAG1.BIN and FRAG2.BIN in turns so that each has several extents."""
    for path, data in content():
        full = os.path.join(root, path)
        if data is None:
            os.mkdir(full)
        else:
            with open(full, "wb") as f:
                f.write(data)
    os.utime(os.path.join(root, "README.TXT"), (README_TIME, README_TIME))

    files = [open(os.path.join(root, "FRAG%d.BIN" % n), "wb", buffering=0) for n in (1, 2)]
    data = [frag_data(1), frag_data(2)]
    for start in range(0, 200000, 20000):
        for f, d in zip(files, data):
            f.write(d[start:start + 20000])
            os.fsync(f.fileno())
    for f in files:
        f.close()

# Descriptors, ECMA 167 and UDF.

def crc_itut(data):
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else crc << 1
            crc &= 0xFFFF
    return crc

def retag(block, at, length, location=None):
    """Recomputes the tag of the descriptor at @at of @length bytes, its location changed when one is given."""
    if location is not None:
        struct.pack_into("<I", block, at + 12, location)
    struct.pack_into("<HH", block, at + 8, crc_itut(block[at + 16:at + length]), length - 16)
    block[at + 4] = (sum(block[at:at + 4]) + sum(block[at + 5:at + 16])) & 0xFF

def tag(ident, location, body, version=2):
    d = bytearray(struct.pack("<HHBBHHHI", ident, version, 0, 0, 1, 0, 0, location)) + body
    retag(d, 0, len(d))
    return bytes(d)

def timestamp(seconds, offset=60):
    import datetime
    t = datetime.datetime.fromtimestamp(seconds, datetime.timezone(datetime.timedelta(minutes=offset)))
    return struct.pack("<HhBBBBBBBB", 0x1000 | (offset & 0xFFF), t.year, t.month, t.day, t.hour, t.minute,
                       t.second, 0, 0, 0)

def regid(ident, suffix=b""):
    return bytes([0]) + ident.ljust(23, b"\0") + suffix.ljust(8, b"\0")

def udf_suffix(revision):
    return struct.pack("<HBB", revision, 0, 0)

def cs0(name):
    if all(ord(c) < 256 for c in name):
        return b"\x08" + name.encode("latin-1")
    return b"\x10" + name.encode("utf-16-be")

def long_ad(length, lba, partition):
    return struct.pack("<IIH", length, lba, partition) + bytes(6)

def fid(characteristic, name, icb, location):
    ident = cs0(name) if name else b""
    body = struct.pack("<HBB", 1, characteristic, len(ident)) + icb + struct.pack("<H", 0) + ident
    body += bytes((4 - (16 + len(body)) % 4) % 4)
    return tag(257, location, body)

def file_entry(extended, location, file_type, flags, permissions, links, length, ads, inline, unique, when,
               revision, blocks_recorded):
    """A File Entry or an Extended File Entry: ads, long allocation descriptors, or inline data."""
    icb_tag = struct.pack("<IHHHBB", 0, 4, 0, 1, 0, file_type) + bytes(6) + struct.pack("<H", flags)
    ts = timestamp(when)
    impl = regid(b"*DOS64 test images", udf_suffix(revision))
    payload = inline if inline is not None else b"".join(ads)
    if extended:
        body = (icb_tag + struct.pack("<IIIHBBIQQQ", 0xFFFFFFFF, 0xFFFFFFFF, permissions, links, 0, 0, 0, length,
                                      length, blocks_recorded) +
                ts + ts + ts + ts + struct.pack("<II", 1, 0) + bytes(16) + bytes(16) + impl +
                struct.pack("<QII", unique, 0, len(payload)) + payload)
        return tag(266, location, body, 3 if revision >= 0x200 else 2)
    body = (icb_tag + struct.pack("<IIIHBBIQQ", 0xFFFFFFFF, 0xFFFFFFFF, permissions, links, 0, 0, 0, length,
                                  blocks_recorded) +
            ts + ts + ts + struct.pack("<I", 1) + bytes(16) + impl + struct.pack("<QII", unique, 0, len(payload)) +
            payload)
    return tag(261, location, body, 3 if revision >= 0x200 else 2)

class Image:
    """A UDF image: its blocks, its partition and its logical volume."""

    def __init__(self, path):
        self.path = path
        self.data = bytearray(open(path, "rb").read())
        self.bs = 2048
        for bs in (512, 1024, 2048, 4096):
            if len(self.data) >= 257 * bs and struct.unpack_from("<H", self.data, 256 * bs)[0] == 2:
                self.bs = bs
                break
        anchor = self.block(256)
        self.vds = [struct.unpack_from("<II", anchor, 16), struct.unpack_from("<II", anchor, 24)]
        self.pd = []
        self.lvd = []
        for length, start in self.vds:
            for lba in range(start, start + length // self.bs):
                ident = struct.unpack_from("<H", self.data, lba * self.bs)[0]
                if ident == 5:
                    self.pd.append(lba)
                elif ident == 6:
                    self.lvd.append(lba)
                elif ident == 8:
                    break
        pd = self.block(self.pd[0])
        self.start, self.length = struct.unpack_from("<II", pd, 188)
        lvd = self.block(self.lvd[0])
        self.revision = struct.unpack_from("<H", lvd, 216 + 24)[0]
        self.fsd = struct.unpack_from("<IIH", lvd, 248)

    def block(self, lba, count=1):
        return self.data[lba * self.bs:(lba + count) * self.bs]

    def put(self, lba, data):
        if len(self.data) < lba * self.bs + len(data):
            self.data.extend(bytes(lba * self.bs + len(data) - len(self.data)))
        self.data[lba * self.bs:lba * self.bs + len(data)] = data

    def save(self):
        open(self.path, "wb").write(self.data)

    def change_descriptors(self, lbas, change):
        """Changes the descriptors at @lbas, of the main and reserve sequences, and recomputes their tags."""
        for lba in lbas:
            d = bytearray(self.block(lba))
            length = change(d)
            retag(d, 0, length)
            self.put(lba, d)

# Discs written once: files added with their VAT.

def vat(path, in_blocks):
    img = Image(path)
    bs = img.bs
    extended = img.revision >= 0x200
    end = len(img.data) // bs

    # The VAT: its File Entry is the last block written.
    last = img.block(end - 1)
    ident = struct.unpack_from("<H", last, 0)[0]
    header = 216 if ident == 266 else 176
    l_ea, l_ad = struct.unpack_from("<II", last, header - 8)
    if struct.unpack_from("<H", last, 34)[0] & 7 != 3:
        sys.exit("vat: the VAT of %s is not in its File Entry" % path)
    table = last[header + l_ea:header + l_ea + l_ad]
    if last[27] == 248:
        lvi = table[4:132]
        entries = list(struct.unpack_from("<%dI" % ((len(table) - 152) // 4), table, 152))
    else:
        lvi = None
        entries = list(struct.unpack_from("<%dI" % ((len(table) - 36) // 4), table, 0))
    old_vat = end - 1 - img.start

    fsd = img.block(img.start + entries[img.fsd[1]])
    root = struct.unpack_from("<IIH", fsd, 400)[1]

    state = {"next": end - img.start, "unique": 16, "files": 0, "dirs": 0}

    def allocate(data):
        lba = state["next"]
        blocks = max(1, (len(data) + bs - 1) // bs)
        img.put(img.start + lba, data.ljust(blocks * bs, b"\0"))
        state["next"] += blocks
        return lba

    def virtual(lba):
        entries.append(lba)
        return len(entries) - 1

    def unique():
        state["unique"] += 1
        return state["unique"]

    def write_file(name, data, flags=0, permissions=0x14A5 | 0x0842):
        """A file: inline when it fits, else in extents, BIG.BIN in three apart; its File Entry in virtual space."""
        room = bs - (216 if extended else 176)
        ads = []
        inline = None
        if len(data) <= room:
            flags |= 3
            inline = data
        elif name == "BIG.BIN":
            third = (len(data) // 3 + bs - 1) // bs * bs
            for at in range(0, len(data), third):
                part = data[at:at + third]
                ads.append(long_ad(len(part), allocate(part), 0))
                allocate(b"gap")
            flags |= 1
        else:
            ads.append(long_ad(len(data), allocate(data), 0))
            flags |= 1
        v = virtual(0)
        blocks = 0 if inline is not None else (len(data) + bs - 1) // bs
        fe = file_entry(extended, v, 5, flags, permissions, 1, len(data), ads, inline, unique(), README_TIME,
                        img.revision, blocks)
        entries[v] = allocate(fe)
        state["files"] += 1
        return v

    def write_dir(children, parent, v=None):
        """A directory of (name, characteristic, virtual address, is a directory)."""
        if v is None:
            v = virtual(0)
        start = state["next"]
        records = fid(0x0A, None, long_ad(bs, parent if parent is not None else v, 1), start)
        for name, characteristic, address in children:
            records += fid(characteristic, name, long_ad(bs, address, 1), start + len(records) // bs)
        data_lba = allocate(records)
        links = 1 + sum(1 for c in children if c[1] & 2)
        fe = file_entry(extended, v, 4, 1, 0x14A5 | 0x0842 | 0x0108, links, len(records),
                        [long_ad(len(records), data_lba, 0)], None, unique(), README_TIME, img.revision,
                        (len(records) + bs - 1) // bs)
        entries[v] = allocate(fe)
        state["dirs"] += 1
        return v

    tree = {}
    for p, data in content():
        tree[p] = data
    extras = [("HIDDEN.TXT", b"Hidden.\r\n", 1, 0, 0x14A5 | 0x0842),
              ("SYSTEM.SYS", b"System.\r\n", 0, 0x0400, 0x14A5 | 0x0842),
              ("READONLY.TXT", b"Read-only.\r\n", 0, 0, 0x14A5),
              ("ARCHIVE.TXT", b"Archive.\r\n", 0, 0x0020, 0x14A5 | 0x0842)]

    def build(prefix, parent, v=None):
        names = [p for p in tree if os.path.dirname(p) == prefix]
        children = []
        # Directories first: their virtual addresses are needed by their parent's identifiers, and their own
        # parent identifiers need the parent's address, given ahead.
        me = v if v is not None else virtual(0)
        for p in names:
            if tree[p] is None:
                children.append((os.path.basename(p), 2, build(p, me)))
            else:
                children.append((os.path.basename(p), 0, write_file(os.path.basename(p), tree[p])))
        if prefix == "":
            for name, data, characteristic, flags, permissions in extras:
                children.append((name, characteristic, write_file(name, data, flags, permissions)))
        return write_dir(children, parent, me)

    build("", None, root)

    # The new VAT, as the last block.
    if img.revision >= 0x200:
        table = (struct.pack("<HH", 152, 0) + (lvi if lvi else bytes(128)) +
                 struct.pack("<IIIHHHH", old_vat, state["files"], state["dirs"], img.revision, img.revision,
                             img.revision, 0) + struct.pack("<%dI" % len(entries), *entries))
        file_type = 248
    else:
        table = (struct.pack("<%dI" % len(entries), *entries) +
                 regid(b"*UDF Virtual Alloc Tbl", udf_suffix(img.revision)) + struct.pack("<I", old_vat))
        file_type = 0
    if in_blocks or len(table) > bs - (216 if extended else 176):
        ads = [long_ad(len(table), allocate(table), 0)]
        fe = file_entry(extended, state["next"], file_type, 1, 0, 1, len(table), ads, None, unique(), README_TIME,
                        img.revision, (len(table) + bs - 1) // bs)
    else:
        fe = file_entry(extended, state["next"], file_type, 3, 0, 1, len(table), [], table, unique(), README_TIME,
                        img.revision, 0)
    allocate(fe)
    del img.data[(img.start + state["next"]) * bs:]
    img.save()

# Sparable partitions: a packet moved to the spare area.

def spare(path):
    img = Image(path)
    bs = img.bs
    lvd = img.block(img.lvd[0])
    m = lvd[440:440 + struct.unpack_from("<I", lvd, 264)[0]]
    if m[0] != 2 or not m[5:28].startswith(b"*UDF Sparable Partition"):
        sys.exit("spare: %s has no sparable partition" % path)
    packet_length, n_tables = struct.unpack_from("<HB", m, 40)
    size = struct.unpack_from("<I", m, 44)[0]
    tables = struct.unpack_from("<%dI" % n_tables, m, 48)

    # The packet holding the start of BIG.BIN's second half, so that the file reads wrong unless it is spared.
    big = pattern(1500000, 7)
    needle = big[761856:761856 + bs]
    at = img.data.find(needle)
    while at >= 0 and at % bs:
        at = img.data.find(needle, at + 1)
    if at < 0:
        sys.exit("spare: BIG.BIN not found in %s" % path)
    packet = (at // bs - img.start) // packet_length * packet_length

    blocks = (size + bs - 1) // bs
    table = bytearray(img.block(tables[0], blocks))
    mapped = struct.unpack_from("<I", table, 56 + 4)[0]
    img.put(mapped, img.block(img.start + packet, packet_length))
    img.put(img.start + packet, b"\xee" * (packet_length * bs))

    for lba in tables:
        table = bytearray(img.block(lba, blocks))
        if struct.unpack_from("<I", table, 56 + 4)[0] != mapped:
            sys.exit("spare: the sparing tables of %s differ" % path)
        struct.pack_into("<I", table, 56, packet)
        struct.pack_into("<I", table, 52, struct.unpack_from("<I", table, 52)[0] + 1)
        retag(table, 0, size)
        img.put(lba, table)
    img.save()

# Metadata partitions: the metadata of a volume written by Linux moved into a Metadata File of several extents.

def metadata(path, revision):
    img = Image(path)
    bs = img.bs
    p0 = img.start

    def fe_at(lba):
        d = bytearray(img.block(p0 + lba))
        ident = struct.unpack_from("<H", d, 0)[0]
        if ident not in (261, 266):
            sys.exit("metadata: no file entry at %d" % lba)
        header = 216 if ident == 266 else 176
        l_ea, l_ad = struct.unpack_from("<II", d, header - 8)
        return d, header, l_ea, l_ad

    def read_ads(d, header, l_ea, l_ad):
        """The short or long allocation descriptors of a file entry, as (length, block)."""
        step = {0: 8, 1: 16}.get(struct.unpack_from("<H", d, 34)[0] & 7)
        if step is None:
            sys.exit("metadata: allocation descriptors must be short or long")
        ads = []
        for at in range(header + l_ea, header + l_ea + l_ad, step):
            length, lba = struct.unpack_from("<II", d, at)
            if length >> 30 == 3:
                sys.exit("metadata: allocation extents are not handled")
            if length & 0x3FFFFFFF:
                ads.append((length, lba))
        return ads

    def write_ads(d, header, l_ea, ads, kind):
        """Replaces the allocation descriptors of a file entry, short (0) or long (1); returns their length."""
        packed = b"".join(struct.pack("<II", length, lba) if kind == 0 else long_ad(length, lba, 0)
                          for length, lba in ads)
        if header + l_ea + len(packed) > bs:
            sys.exit("metadata: the allocation descriptors of a file do not fit")
        d[header + l_ea:] = packed.ljust(bs - header - l_ea, b"\0")
        struct.pack_into("<H", d, 34, (struct.unpack_from("<H", d, 34)[0] & ~7) | kind)
        struct.pack_into("<I", d, header - 4, len(packed))
        return len(packed)

    # Every block of metadata: the File Set Descriptor, file entries and directories.
    fsd = img.fsd[1]
    meta = {fsd}
    files = []
    dirs = []
    pending = [struct.unpack_from("<IIH", img.block(p0 + fsd), 400)[1]]
    seen = set()
    while pending:
        lba = pending.pop()
        if lba in seen:
            continue
        seen.add(lba)
        meta.add(lba)
        d, header, l_ea, l_ad = fe_at(lba)
        flags = struct.unpack_from("<H", d, 34)[0]
        if d[27] != 4:
            files.append(lba)
            continue
        dirs.append(lba)
        records = b""
        if flags & 7 == 3:
            records = bytes(d[header + l_ea:header + l_ea + l_ad])
        for length, start in read_ads(d, header, l_ea, l_ad) if flags & 7 != 3 else []:
            n = ((length & 0x3FFFFFFF) + bs - 1) // bs
            meta.update(range(start, start + n))
            records += img.block(p0 + start, n)[:length & 0x3FFFFFFF]
        at = 0
        while at + 38 <= len(records) and struct.unpack_from("<H", records, at)[0] == 257:
            characteristic, l_fi = records[at + 18], records[at + 19]
            icb = struct.unpack_from("<I", records, at + 24)[0]
            l_iu = struct.unpack_from("<H", records, at + 36)[0]
            if not characteristic & 0x0C:
                pending.append(icb)
            at += (38 + l_iu + l_fi + 3) // 4 * 4

    # The Metadata File: the runs of metadata blocks, in reverse order, so that its addresses are not the partition's.
    runs = []
    for lba in sorted(meta):
        if runs and runs[-1][0] + runs[-1][1] == lba:
            runs[-1][1] += 1
        else:
            runs.append([lba, 1])
    runs.reverse()
    if len(runs) < 2:
        sys.exit("metadata: the metadata of %s is in one run" % path)
    address = {}
    total = 0
    for start, n in runs:
        for i in range(n):
            address[start + i] = total + i
        total += n

    # Its two File Entries, in free blocks at the end of the partition.
    meta_lba, mirror_lba = img.length - 8, img.length - 7
    if any(img.block(p0 + b) != bytes(bs) for b in (meta_lba, mirror_lba)):
        sys.exit("metadata: the end of the partition of %s is not free" % path)

    def move_identifiers(data, first, end, location):
        """Points the identifiers in data[first:end] to the metadata partition; their tags to their blocks."""
        at = first
        while at + 38 <= end and struct.unpack_from("<H", data, at)[0] == 257:
            l_fi = data[at + 19]
            l_iu = struct.unpack_from("<H", data, at + 36)[0]
            size = (38 + l_iu + l_fi + 3) // 4 * 4
            icb = struct.unpack_from("<I", data, at + 24)[0]
            struct.pack_into("<IH", data, at + 24, address[icb], 1)
            retag(data, at, size, location(at))
            at += size

    # Directories: identifiers to the metadata partition, their tags to its addresses.
    for lba in dirs:
        d, header, l_ea, l_ad = fe_at(lba)
        if struct.unpack_from("<H", d, 34)[0] & 7 == 3:
            move_identifiers(d, header + l_ea, header + l_ea + l_ad, lambda at: address[lba])
            retag(d, 0, header + l_ea + l_ad, address[lba])
            img.put(p0 + lba, d)
            continue
        # The directory whole, as identifiers may cross from one extent to the next.
        ads = read_ads(d, header, l_ea, l_ad)
        blocks = []
        for length, start in ads:
            blocks.extend(range(start, start + ((length & 0x3FFFFFFF) + bs - 1) // bs))
        data = bytearray(b"".join(img.block(p0 + b) for b in blocks))
        move_identifiers(data, 0, len(data), lambda at: address[blocks[at // bs]])
        for i, b in enumerate(blocks):
            img.put(p0 + b, data[i * bs:(i + 1) * bs])
        l_ad = write_ads(d, header, l_ea, [(length, address[start]) for length, start in ads], 0)
        retag(d, 0, header + l_ea + l_ad, address[lba])
        img.put(p0 + lba, d)

    # Files: their data stays in the physical partition, which long allocation descriptors name.
    for lba in files:
        d, header, l_ea, l_ad = fe_at(lba)
        if struct.unpack_from("<H", d, 34)[0] & 7 != 3:
            l_ad = write_ads(d, header, l_ea, read_ads(d, header, l_ea, l_ad), 1)
        retag(d, 0, header + l_ea + l_ad, address[lba])
        img.put(p0 + lba, d)

    # The File Set Descriptor.
    d = bytearray(img.block(p0 + fsd))
    root = struct.unpack_from("<I", d, 404)[0]
    struct.pack_into("<IH", d, 404, address[root], 1)
    d[416 + 24:416 + 26] = struct.pack("<H", revision)
    retag(d, 0, 512, address[fsd])
    img.put(p0 + fsd, d)

    # The Metadata File and its mirror, with the same extents.
    ads = []
    for start, n in runs:
        ads.append(struct.pack("<II", n * bs, start))
    for lba, file_type in ((meta_lba, 250), (mirror_lba, 251)):
        icb_tag = struct.pack("<IHHHBB", 0, 4, 0, 1, 0, file_type) + bytes(6) + struct.pack("<H", 0)
        ts = timestamp(README_TIME)
        payload = b"".join(ads)
        body = (icb_tag + struct.pack("<IIIHBBIQQQ", 0, 0, 0, 1, 0, 0, 0, total * bs, total * bs, total) +
                ts + ts + ts + ts + struct.pack("<II", 1, 0) + bytes(16) + bytes(16) +
                regid(b"*DOS64 test images", udf_suffix(revision)) + struct.pack("<QII", 0, 0, len(payload)) +
                payload)
        img.put(p0 + lba, tag(266, lba, body, 3).ljust(bs, b"\0"))

    # The partition map, and the File Set Descriptor's place in it.
    def change_lvd(d):
        table_length, n_maps = struct.unpack_from("<II", d, 264)
        if n_maps != 1:
            sys.exit("metadata: %s has more than one partition map" % path)
        partition = struct.unpack_from("<H", d, 440 + 4)[0]
        m = (bytes([2, 64, 0, 0]) + regid(b"*UDF Metadata Partition", udf_suffix(revision)) +
             struct.pack("<HHIIIIHB", 1, partition, meta_lba, mirror_lba, 0xFFFFFFFF, 32, 1, 0))
        m = m.ljust(64, b"\0")
        d[440 + table_length:440 + table_length + 64] = m
        struct.pack_into("<II", d, 264, table_length + 64, 2)
        struct.pack_into("<IH", d, 252, address[fsd], 1)
        d[216 + 24:216 + 26] = struct.pack("<H", revision)
        return 440 + table_length + 64

    img.change_descriptors(img.lvd, change_lvd)
    img.save()

def access(path, access_type):
    img = Image(path)

    def change(d):
        struct.pack_into("<I", d, 184, access_type)
        return 512

    img.change_descriptors(img.pd, change)
    img.save()

if __name__ == "__main__":
    command = sys.argv[1]
    if command == "populate":
        populate(sys.argv[2])
    elif command == "vat":
        vat(sys.argv[2], len(sys.argv) > 3)
    elif command == "spare":
        spare(sys.argv[2])
    elif command == "metadata":
        metadata(sys.argv[2], int(sys.argv[3], 16))
    elif command == "access":
        access(sys.argv[2], int(sys.argv[3]))
    else:
        sys.exit("unknown command " + command)