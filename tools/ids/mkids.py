#!/usr/bin/env python3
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
# Builds \DOS64\SYSINFO.IDS, the PCI and USB names SYSINFO shows, from the pciids and usbids databases in third_party:
# vendors, devices, subsystems and classes of PCI, and vendors, products and classes of USB.
#
# The file is little-endian: the magic "DOS64IDS", the version, and the count of sections, then a table of sections
# (kind, count, offset, record size), each a table of records sorted by their keys, and the strings, UTF-8 with a NUL
# after each, which records name by their offset among them. A record is its key, then the offset of its name:
#
#   1 PCI vendors       vendor (2), 0 (2)                                   then the name (4)
#   2 PCI devices       vendor (2), device (2)
#   3 PCI subsystems    vendor (2), device (2), subsystem vendor (2), subsystem (2)
#   4 PCI classes       class (1), subclass (1), interface (1), level (1: 1 class, 2 subclass, 3 interface)
#   5 USB vendors       vendor (2), 0 (2)
#   6 USB products      vendor (2), product (2)
#   7 USB classes       class (1), subclass (1), protocol (1), level (1)
#   8 versions          the PCI database's, then the USB one's: the name alone
#   9 strings           the strings; the count is their bytes
#  10 notices           the PCI database's header comment, then the USB one's, which carry their copyright and
#                       license, kept with the data: the name alone

import argparse
import re
import struct
import sys

HEX = r"([0-9a-fA-F]+)"

def parse(path, usb):
    """Returns (vendors, devices, subsystems, classes, version) of a pci.ids or usb.ids file."""
    vendors, devices, subsystems, classes = {}, {}, {}, {}
    version = ""
    notice = []
    header = True
    vendor = device = None
    klass = sub = None
    in_classes = False

    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.rstrip("\n").rstrip("\r")

            if line.startswith("#") and header:
                notice.append(line.lstrip("#").strip())

            if not line.startswith("#"):
                header = False

            if line.startswith("#"):
                m = re.match(r"#\s*Version:\s*(.*)", line)

                if m:
                    version = m.group(1).strip()

                continue

            if not line.strip():
                continue

            # A section of another kind ends the vendors and the classes: usb.ids has several after its classes.
            if not line.startswith("\t"):
                m = re.match(r"C " + HEX + r"\s+(.*)", line)

                if m:
                    in_classes = True
                    klass, sub = int(m.group(1), 16), None
                    classes[(klass, 0, 0, 1)] = m.group(2).strip()
                    continue

                m = re.match(HEX + r"\s\s(.*)", line)

                if m and not in_classes and len(m.group(1)) == 4:
                    vendor, device = int(m.group(1), 16), None
                    vendors[vendor] = m.group(2).strip()
                    continue

                # Another section: AT, HID, R, L and the others of usb.ids.
                vendor = klass = None
                in_classes = False
                continue

            if in_classes and klass is not None:
                m = re.match(r"\t\t" + HEX + r"\s+(.*)", line)

                if m and sub is not None:
                    classes[(klass, sub, int(m.group(1), 16), 3)] = m.group(2).strip()
                    continue

                m = re.match(r"\t" + HEX + r"\s+(.*)", line)

                if m:
                    sub = int(m.group(1), 16)
                    classes[(klass, sub, 0, 2)] = m.group(2).strip()

                continue

            if vendor is None:
                continue

            m = re.match(r"\t\t" + HEX + r" " + HEX + r"\s+(.*)", line)

            if m and device is not None and not usb:
                subsystems[(vendor, device, int(m.group(1), 16), int(m.group(2), 16))] = m.group(3).strip()
                continue

            m = re.match(r"\t" + HEX + r"\s\s(.*)", line)

            if m:
                device = int(m.group(1), 16)
                devices[(vendor, device)] = m.group(2).strip()

    return vendors, devices, subsystems, classes, version, "\n".join(notice).strip()

class Strings:
    def __init__(self):
        self.data = bytearray()
        self.offsets = {}

    def add(self, text):
        if text not in self.offsets:
            self.offsets[text] = len(self.data)
            self.data += text.encode("utf-8") + b"\0"

        return self.offsets[text]

def main():
    parser = argparse.ArgumentParser(description="Builds SYSINFO.IDS")
    parser.add_argument("--pci", required=True)
    parser.add_argument("--usb", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    pv, pd, ps, pc, pci_version, pci_notice = parse(args.pci, False)
    uv, ud, _, uc, usb_version, usb_notice = parse(args.usb, True)

    if not pv or not pd or not pc or not uv or not ud or not uc:
        sys.exit("mkids: a database is empty or not understood")

    strings = Strings()
    sections = []

    def table(kind, size, records):
        sections.append((kind, len(records), size, b"".join(records)))

    table(1, 8, [struct.pack("<HHI", v, 0, strings.add(n)) for v, n in sorted(pv.items())])
    table(2, 8, [struct.pack("<HHI", v, d, strings.add(n)) for (v, d), n in sorted(pd.items())])
    table(3, 12, [struct.pack("<HHHHI", v, d, sv, sd, strings.add(n)) for (v, d, sv, sd), n in sorted(ps.items())])
    table(4, 8, [struct.pack("<BBBBI", c, s, i, l, strings.add(n)) for (c, s, i, l), n in sorted(pc.items())])
    table(5, 8, [struct.pack("<HHI", v, 0, strings.add(n)) for v, n in sorted(uv.items())])
    table(6, 8, [struct.pack("<HHI", v, d, strings.add(n)) for (v, d), n in sorted(ud.items())])
    table(7, 8, [struct.pack("<BBBBI", c, s, p, l, strings.add(n)) for (c, s, p, l), n in sorted(uc.items())])
    table(8, 4, [struct.pack("<I", strings.add(pci_version)), struct.pack("<I", strings.add(usb_version))])
    table(10, 4, [struct.pack("<I", strings.add(pci_notice)), struct.pack("<I", strings.add(usb_notice))])
    sections.append((9, len(strings.data), 1, bytes(strings.data)))

    head = 16 + 16 * len(sections)
    out = bytearray(b"DOS64IDS" + struct.pack("<II", 1, len(sections)))
    offset = head

    for kind, count, size, data in sections:
        out += struct.pack("<IIII", kind, count, offset, size)
        offset += len(data)

    for _, _, _, data in sections:
        out += data

    with open(args.output, "wb") as f:
        f.write(out)

if __name__ == "__main__":
    main()