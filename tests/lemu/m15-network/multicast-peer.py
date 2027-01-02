#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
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
# The other host of NETTEST MULTICAST, on a port of the VM's hub: QEMU's socket network carries each Ethernet frame as
# a UDP datagram. It prints the IGMP messages DOS64 sends and, when DOS64 sends to 239.1.2.3:7200, asks the network who
# is in its groups and sends "world" to the group.
#
# Usage: multicast-peer.py [listen-port [qemu-port]], with QEMU's
# -netdev socket,udp=127.0.0.1:<listen-port>,localaddr=127.0.0.1:<qemu-port>

import socket
import struct
import sys

MAC = bytes.fromhex("5254000000ee")
ADDRESS = bytes([10, 0, 2, 77])
GROUP = bytes([239, 1, 2, 3])
ALL_HOSTS = bytes([224, 0, 0, 1])
NAMES = {0x12: "report (v1)", 0x16: "report", 0x17: "leave"}


def checksum(data):
    data += b"\0" * (len(data) % 2)
    total = sum(struct.unpack(f"!{len(data) // 2}H", data))

    while total >> 16:
        total = (total & 0xFFFF) + (total >> 16)

    return ~total & 0xFFFF


def frame(destination, protocol, payload):
    mac = bytes([1, 0, 0x5E, destination[1] & 0x7F, destination[2], destination[3]])
    header = struct.pack("!BBHHHBBH4s4s", 0x45, 0, 20 + len(payload), 1, 0, 1, protocol, 0, ADDRESS, destination)
    header = header[:10] + struct.pack("!H", checksum(header)) + header[12:]

    return (mac + MAC + b"\x08\x00" + header + payload).ljust(60, b"\0")


def main():
    here = int(sys.argv[1]) if len(sys.argv) > 1 else 5310
    there = int(sys.argv[2]) if len(sys.argv) > 2 else 5311
    wire = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    wire.bind(("127.0.0.1", here))
    print(f"waiting on port {here}", flush=True)

    while True:
        data = wire.recv(65536)

        if len(data) < 34 or data[12:14] != b"\x08\x00":
            continue

        ip = data[14:]
        length = (ip[0] & 15) * 4
        destination = ip[16:20]
        body = ip[length:struct.unpack("!H", ip[2:4])[0]]

        if ip[9] == 2:
            print(f"IGMP {NAMES.get(body[0], body[0])} for {socket.inet_ntoa(body[4:8])}, TTL {ip[8]}, "
                  f"header of {length} bytes, to {data[:6].hex(':')}", flush=True)
        elif ip[9] == 17 and destination == GROUP and body[2:4] == struct.pack("!H", 7200):
            print(f"\"{body[8:].decode()}\" to the group, TTL {ip[8]}, to {data[:6].hex(':')}", flush=True)

            # A query of IGMPv2, answered within a second.
            query = struct.pack("!BBH4s", 0x11, 10, 0, bytes(4))
            query = query[:2] + struct.pack("!H", checksum(query)) + query[4:]
            wire.sendto(frame(ALL_HOSTS, 2, query), ("127.0.0.1", there))

            # UDP's checksum of 0 says there is none.
            datagram = struct.pack("!HHHH", 5000, 7200, 13, 0) + b"world"
            wire.sendto(frame(GROUP, 17, datagram), ("127.0.0.1", there))


if __name__ == "__main__":
    main()