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
# Loses TCP segments between QEMU and DOS64, to test TCP's loss recovery: QEMU's networks lose nothing. Each frame
# with TCP data is dropped with the probability given, from a seeded generator so that runs repeat; every other frame
# goes through. Each way's bursts of data are timed: a burst ends after 2 seconds without data that way.
#
#   loss-relay.py dgram <loss> [seed]
#       Two VMs, each with -netdev dgram,id=net0,local.type=inet,local.host=127.0.0.1,local.port=47101 (47102 for the
#       second),remote.type=inet,remote.host=127.0.0.1,remote.port=47201 (47202), and different MAC addresses.
#   loss-relay.py redirect <out.sock> <in.sock> <loss> [seed]
#       One VM with user networking, whose frames to QEMU pass through a filter-redirector: -chardev
#       socket,id=lo,path=<out.sock>,server=on,wait=off -chardev socket,id=li,path=<in.sock>,server=on,wait=off
#       -object filter-redirector,id=r0,netdev=net0,queue=rx,outdev=lo,indev=li. Only what DOS64 sends is lost.

import random
import select
import socket
import struct
import sys
import time

def tcp_payload(frame):
    """The bytes of TCP data an Ethernet frame carries."""
    if len(frame) < 34 or frame[12:14] != b"\x08\x00" or frame[23] != 6:
        return 0
    ihl = (frame[14] & 15) * 4
    total = struct.unpack(">H", frame[16:18])[0]
    tcp = 14 + ihl
    if len(frame) < tcp + 13:
        return 0
    return max(0, total - ihl - (frame[tcp + 12] >> 4) * 4)

class Bursts:
    def __init__(self, loss, seed):
        self.loss, self.random, self.ways = loss, random.Random(seed), {}

    def keep(self, way, frame):
        """Whether the frame goes on; counts it."""
        n = tcp_payload(frame)
        if not n:
            return True
        now = time.monotonic()
        w = self.ways.setdefault(way, {"first": now, "bytes": 0, "segments": 0, "dropped": 0})
        w["last"] = now
        w["bytes"] += n
        w["segments"] += 1
        if self.random.random() < self.loss:
            w["dropped"] += 1
            return False
        return True

    def report(self):
        now = time.monotonic()
        for way, w in list(self.ways.items()):
            if now - w["last"] > 2:
                took = w["last"] - w["first"]
                if w["bytes"] > 1000000 and took > 0:
                    print(f"{way}: {w['bytes']} bytes in {w['segments']} segments, {w['dropped']} dropped, "
                          f"{took:.2f} s, {w['bytes'] * 8 / took / 1e6:.1f} Mbit/s", flush=True)
                del self.ways[way]

def dgram(loss, seed):
    first = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    first.bind(("127.0.0.1", 47201))
    second = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    second.bind(("127.0.0.1", 47202))
    bursts = Bursts(loss, seed)
    while True:
        ready, _, _ = select.select([first, second], [], [], 0.5)
        for s in ready:
            frame = s.recv(65536)
            if s is first and bursts.keep("first to second", frame):
                second.sendto(frame, ("127.0.0.1", 47102))
            elif s is second and bursts.keep("second to first", frame):
                first.sendto(frame, ("127.0.0.1", 47101))
        bursts.report()

def redirect(out_path, in_path, loss, seed):
    out = socket.socket(socket.AF_UNIX)
    out.connect(out_path)
    back = socket.socket(socket.AF_UNIX)
    back.connect(in_path)
    bursts, pending = Bursts(loss, seed), b""
    while True:
        ready, _, _ = select.select([out], [], [], 0.5)
        if ready:
            data = out.recv(1 << 20)
            if not data:
                break
            pending += data
            # The filter's frames: their length, big-endian, then the frame.
            while len(pending) >= 4:
                n = struct.unpack(">I", pending[:4])[0]
                if len(pending) < 4 + n:
                    break
                frame, pending = pending[4:4 + n], pending[4 + n:]
                if bursts.keep("DOS64 to QEMU", frame):
                    back.sendall(struct.pack(">I", n) + frame)
        bursts.report()

if len(sys.argv) >= 3 and sys.argv[1] == "dgram":
    dgram(float(sys.argv[2]), int(sys.argv[3]) if len(sys.argv) > 3 else 1)
elif len(sys.argv) >= 5 and sys.argv[1] == "redirect":
    redirect(sys.argv[2], sys.argv[3], float(sys.argv[4]), int(sys.argv[5]) if len(sys.argv) > 5 else 1)
else:
    sys.exit(__doc__ or "usage: loss-relay.py dgram <loss> [seed] | redirect <out.sock> <in.sock> <loss> [seed]")