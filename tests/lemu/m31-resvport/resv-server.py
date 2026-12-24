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
# The server and the check of M31's reserved ports: serve listens on the host's 127.0.0.1 port 5111 (or the one given),
# which the VM's 10.0.2.2 reaches through QEMU's user network, answers each "RESVTEST n" line with "OK n" and logs it;
# check reads the VM's network capture (QEMU's filter-dump) and checks the ports RESVTEST.SYS's connections came from,
# which QEMU's user network hides from the server: of each run's three, the first two between 1023 and 512, no port
# taken twice in the capture, and the third from 49152 up.
#
# Usage: resv-server.py serve [port]
#        resv-server.py check <capture.pcap> [port]

import socket
import struct
import sys
import threading

def serve(port):
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind(("127.0.0.1", port))
    listener.listen(8)
    print(f"resv-server: listening on 127.0.0.1:{port}", flush=True)

    def answer(conn):
        with conn:
            line = b""

            while not line.endswith(b"\n"):
                piece = conn.recv(64)

                if not piece:
                    return

                line += piece

            text = line.decode("ascii", "replace").strip()
            print(f"resv-server: {text}", flush=True)
            conn.sendall(b"OK " + text.split()[-1].encode() + b"\n")

    while True:
        conn, _ = listener.accept()
        threading.Thread(target=answer, args=(conn,), daemon=True).start()

def syn_ports(path, port):
    """The source ports of the SYNs to port in the capture, in their order, each once."""
    with open(path, "rb") as f:
        data = f.read()

    magic = struct.unpack("<I", data[:4])[0]
    endian = "<" if magic in (0xA1B2C3D4, 0xA1B23C4D) else ">"
    offset, ports = 24, []

    while offset + 16 <= len(data):
        captured = struct.unpack(endian + "I", data[offset + 8:offset + 12])[0]
        frame = data[offset + 16:offset + 16 + captured]
        offset += 16 + captured

        if len(frame) < 34 or frame[12:14] != b"\x08\x00" or frame[23] != 6:
            continue

        tcp = frame[14 + (frame[14] & 15) * 4:]
        source, destination = struct.unpack(">HH", tcp[:4])
        flags = tcp[13]

        if destination == port and flags & 0x12 == 0x02 and source not in ports:
            ports.append(source)

    return ports

def check(path, port):
    """Each run's three connections: two from reserved ports, none of them taken twice, then an ordinary one."""
    ports = syn_ports(path, port)
    print(f"resv-server: connections to {port} came from {ports}")
    runs = [ports[i:i + 3] for i in range(0, len(ports), 3)]
    reserved = [p for run in runs for p in run[:2]]
    ok = (len(ports) >= 3 and len(ports) % 3 == 0 and all(512 <= p <= 1023 for p in reserved)
          and len(set(reserved)) == len(reserved) and all(run[2] >= 49152 for run in runs))
    print("resv-server: " + ("passed" if ok else "FAILED"))
    return 0 if ok else 1

if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "serve":
        serve(int(sys.argv[2]) if len(sys.argv) > 2 else 5111)
    elif len(sys.argv) >= 3 and sys.argv[1] == "check":
        sys.exit(check(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 5111))
    else:
        print(__doc__ or "usage: resv-server.py serve [port] | check <capture.pcap> [port]")
        sys.exit(2)