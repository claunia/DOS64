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
# The m32-vboxsf scenario's serial line: VirtualBox makes COM1 a Unix socket, which this connects to, appending all it
# reads to a log, and sending what is written to a FIFO, such as the debug monitor's "screen" command. It runs until
# the socket closes, when the virtual machine powers off.
#
# Usage: serial.py <socket> <log> <fifo>

import os
import select
import socket
import sys
import time

def main():
    if len(sys.argv) != 4:
        sys.exit('usage: serial.py <socket> <log> <fifo>')

    path, log_path, fifo_path = sys.argv[1:]

    for _ in range(100):
        try:
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.connect(path)
            break
        except OSError:
            time.sleep(0.1)
    else:
        sys.exit('serial.py: cannot connect to ' + path)

    if not os.path.exists(fifo_path):
        os.mkfifo(fifo_path)

    fifo = os.open(fifo_path, os.O_RDWR | os.O_NONBLOCK)

    with open(log_path, 'ab', buffering=0) as log:
        while True:
            ready, _, _ = select.select([s, fifo], [], [])

            if s in ready:
                data = s.recv(65536)

                if not data:
                    break

                log.write(data)

            if fifo in ready:
                data = os.read(fifo, 4096)

                if data:
                    s.sendall(data)

main()