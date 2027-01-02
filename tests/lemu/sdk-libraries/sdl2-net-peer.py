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
# The host that SDL2NET.EXE talks to: sdl2-net-peer.py ports-file. It echoes UDP datagrams, echoes the bytes that
# follow a 32-bit length on TCP and then closes, and connects to the guest's listener through QEMU's forwarded port,
# again until the guest answers. It writes "udp-port tcp-port forwarded-port" to the file, and runs until killed.

import os
import socket
import sys
import threading
import time


def udp(server):
    while True:
        data, sender = server.recvfrom(65536)
        server.sendto(data, sender)


def exactly(connection, length):
    data = b""

    while len(data) < length:
        piece = connection.recv(length - len(data))

        if not piece:
            raise ConnectionError("closed early")

        data += piece

    return data


def echo(connection):
    with connection:
        try:
            connection.sendall(exactly(connection, int.from_bytes(exactly(connection, 4), "big")))
        except OSError:
            pass


def tcp(server):
    while True:
        connection, _ = server.accept()
        threading.Thread(target=echo, args=(connection,), daemon=True).start()


def call(port):
    while True:
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=5) as connection:
                connection.sendall(b"hello")

                # A forwarded port accepts at once, and closes when the guest does not listen.
                if exactly(connection, 5) != b"world":
                    print("sdl2-net-peer: unexpected answer", file=sys.stderr)
        except OSError:
            pass

        time.sleep(0.5)


def main():
    datagrams = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    datagrams.bind(("127.0.0.1", 0))
    streams = socket.create_server(("127.0.0.1", 0))

    # A free port for QEMU to forward, which binds it after this socket closes.
    with socket.create_server(("127.0.0.1", 0)) as probe:
        forwarded = probe.getsockname()[1]

    threading.Thread(target=udp, args=(datagrams,), daemon=True).start()
    threading.Thread(target=tcp, args=(streams,), daemon=True).start()

    with open(sys.argv[1] + ".new", "w", encoding="ascii") as file:
        print(datagrams.getsockname()[1], streams.getsockname()[1], forwarded, file=file)

    os.replace(sys.argv[1] + ".new", sys.argv[1])
    call(forwarded)


main()