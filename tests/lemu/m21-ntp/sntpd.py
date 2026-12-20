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
# A test SNTP server for NTP.EXE's scenario: answers every request on 127.0.0.1:1123 as a stratum 2 server, with the
# UTC second it is given (seconds since 1970) plus the time since it started. QEMU's user network takes the guest's
# 10.0.2.2:1123 to it.
#
# Usage: python3 -I tests/lemu/m21-ntp/sntpd.py <seconds since 1970>

import socket, struct, time
import sys
BASE = int(sys.argv[1]) + 2208988800
start = time.monotonic()
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.bind(("127.0.0.1", 1123))
def ts(t):
    return struct.pack("!II", int(t), int((t % 1) * 2**32))
while True:
    data, peer = s.recvfrom(512)
    if len(data) < 48 or data[0] & 7 != 3:
        continue
    now = BASE + time.monotonic() - start
    reply = bytes([0x24, 2, 6, 0xE9]) + bytes(8) + b"TEST" + ts(now) + data[40:48] + ts(now) + ts(now)
    s.sendto(reply, peer)
    print("answered", peer, flush=True)