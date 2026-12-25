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
# The host's side of QEMU's guest agent, for the qemuga scenario: connects to the agent's socket, as libvirt does, and
# checks DOS64's answers to the requests QEMUGA carries out, ending with guest-shutdown.
#
# Usage: qga.py SOCKET [--expect-host-name NAME] [--file-check FILE]
#
# It waits for the agent with guest-sync-delimited, as libvirt does when it connects, then sends each request and
# checks its answer, printing a line for each. --file-check writes FILE with what it wrote to C:\QGATEST.BIN, for the
# scenario to compare with what the disk holds once DOS64 is off. Exit code 0 when every check passed.

import argparse
import base64
import json
import os
import random
import socket
import sys
import time

class Agent:
    def __init__(self, path):
        self.path = path
        self.sock = None
        self.pending = b""

    def connect(self, timeout):
        deadline = time.time() + timeout
        while True:
            try:
                self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.sock.connect(self.path)
                return
            except OSError:
                self.sock.close()
                if time.time() > deadline:
                    raise
                time.sleep(0.5)

    def send(self, data):
        self.sock.sendall(data)

    def read_line(self, timeout):
        """One line of the agent's, or None when none comes in time."""
        deadline = time.time() + timeout
        while b"\n" not in self.pending:
            left = deadline - time.time()
            if left <= 0:
                return None
            self.sock.settimeout(left)
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                return None
            if not chunk:
                raise ConnectionError("the agent's socket closed")
            self.pending += chunk
        line, self.pending = self.pending.split(b"\n", 1)
        return line

    def sync(self, timeout):
        """guest-sync-delimited until the agent answers it, as libvirt does: the answer after the 0xFF."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            ident = random.randint(1, 2**31)
            request = {"execute": "guest-sync-delimited", "arguments": {"id": ident}}
            self.pending = b""
            self.send(b"\xff" + json.dumps(request).encode() + b"\n")
            end = time.time() + 3
            while time.time() < end:
                line = self.read_line(end - time.time())
                if line is None:
                    break
                if b"\xff" in line:
                    line = line[line.rindex(b"\xff") + 1:]
                try:
                    answer = json.loads(line)
                except ValueError:
                    continue
                if answer.get("return") == ident:
                    return True
        return False

    def ask(self, command, arguments=None, timeout=30, answer=True):
        request = {"execute": command}
        if arguments is not None:
            request["arguments"] = arguments
        self.send(json.dumps(request).encode() + b"\n")
        if not answer:
            return None
        line = self.read_line(timeout)
        if line is None:
            raise TimeoutError(command + ": no answer")
        return json.loads(line)

failures = 0

def check(name, ok, detail=""):
    global failures
    print(("PASS " if ok else "FAIL ") + name + (": " + detail if detail else ""), flush=True)
    if not ok:
        failures += 1

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("socket")
    parser.add_argument("--expect-host-name", default="DOS64")
    parser.add_argument("--file-check")
    parser.add_argument("--timeout", type=int, default=180)
    args = parser.parse_args()

    agent = Agent(args.socket)
    agent.connect(30)
    check("guest-sync-delimited", agent.sync(args.timeout))

    a = agent.ask("guest-sync", {"id": 4242})
    check("guest-sync", a == {"return": 4242}, json.dumps(a))

    a = agent.ask("guest-ping", None)
    check("guest-ping", a == {"return": {}}, json.dumps(a))

    a = agent.ask("guest-info")
    names = {c["name"]: c["enabled"] for c in a.get("return", {}).get("supported_commands", [])}
    check("guest-info", names.get("guest-ping") is True and names.get("guest-get-vcpus") is False,
          "version " + str(a.get("return", {}).get("version")) + ", " + str(len(names)) + " commands")

    a = agent.ask("guest-get-osinfo")
    check("guest-get-osinfo", a.get("return", {}).get("id") == "dos64", json.dumps(a))

    a = agent.ask("guest-get-host-name")
    check("guest-get-host-name", a.get("return", {}).get("host-name") == args.expect_host_name, json.dumps(a))

    a = agent.ask("guest-get-time")
    skew = abs(a.get("return", 0) / 1e9 - time.time())
    check("guest-get-time", skew < 120, "%.1f s from the host's clock" % skew)

    a = agent.ask("guest-get-timezone")
    check("guest-get-timezone", "offset" in a.get("return", {}), json.dumps(a))

    a = agent.ask("guest-frobnicate")
    check("unknown command", a.get("error", {}).get("class") == "CommandNotFound", json.dumps(a))

    a = agent.ask("guest-get-vcpus")
    check("disabled command", "has been disabled" in a.get("error", {}).get("desc", ""), json.dumps(a))

    # Files: 50,000 bytes of every value, written in two pieces, read back, sought and appended to.
    data = bytes(random.Random(7).randrange(256) for _ in range(50000))
    a = agent.ask("guest-file-open", {"path": "C:\\QGATEST.BIN", "mode": "wb"})
    handle = a.get("return")
    ok = isinstance(handle, int)
    for piece in (data[:30000], data[30000:]):
        a = agent.ask("guest-file-write", {"handle": handle, "buf-b64": base64.b64encode(piece).decode()})
        ok = ok and a.get("return", {}).get("count") == len(piece)
    ok = ok and agent.ask("guest-file-close", {"handle": handle}) == {"return": {}}
    check("guest-file-write", ok)

    a = agent.ask("guest-file-open", {"path": "C:\\QGATEST.BIN", "mode": "r"})
    handle = a.get("return")
    got = b""
    eof = False
    while not eof and len(got) <= len(data):
        a = agent.ask("guest-file-read", {"handle": handle, "count": 49152})
        r = a.get("return", {})
        got += base64.b64decode(r.get("buf-b64", ""))
        eof = r.get("eof", True)
    check("guest-file-read", got == data, "%d bytes read back" % len(got))

    a = agent.ask("guest-file-seek", {"handle": handle, "offset": -10, "whence": "end"})
    pos = a.get("return", {}).get("position")
    a = agent.ask("guest-file-read", {"handle": handle, "count": 100})
    tail = base64.b64decode(a.get("return", {}).get("buf-b64", ""))
    check("guest-file-seek", pos == len(data) - 10 and tail == data[-10:], "position %s" % pos)
    agent.ask("guest-file-close", {"handle": handle})

    a = agent.ask("guest-file-open", {"path": "C:\\QGATEST.BIN", "mode": "a"})
    handle = a.get("return")
    agent.ask("guest-file-write", {"handle": handle, "buf-b64": base64.b64encode(b"END").decode()})
    agent.ask("guest-file-flush", {"handle": handle})
    agent.ask("guest-file-close", {"handle": handle})
    data += b"END"
    a = agent.ask("guest-file-open", {"path": "C:\\NOSUCH\\FILE.TXT"})
    check("guest-file-open error", "error" in a, json.dumps(a))

    if args.file_check:
        with open(args.file_check, "wb") as f:
            f.write(data)

    a = agent.ask("guest-get-fsinfo")
    drives = {d["name"]: d for d in a.get("return", [])}
    c = drives.get("C:", {})
    sizes = c.get("total-bytes", 0) > c.get("used-bytes", 0) > 0
    check("guest-get-fsinfo", c.get("type", "").startswith("FAT") and sizes,
          ", ".join("%s %s" % (n, d["type"]) for n, d in drives.items()))

    # The network card's address comes from DHCP, which may still be on its way.
    deadline = time.time() + 60
    while True:
        a = agent.ask("guest-network-get-interfaces")
        cards = a.get("return", [])
        addresses = [ip["ip-address"] for card in cards for ip in card.get("ip-addresses", [])]
        if "10.0.2.15" in addresses or time.time() > deadline:
            break
        time.sleep(2)
    macs = [card.get("hardware-address") for card in cards]
    check("guest-network-get-interfaces", "52:54:00:12:34:56" in macs and "10.0.2.15" in addresses,
          json.dumps(cards))

    a = agent.ask("guest-exec", {"path": "VER", "capture-output": True})
    pid = a.get("return", {}).get("pid")
    status = {}
    deadline = time.time() + 60
    while time.time() < deadline:
        status = agent.ask("guest-exec-status", {"pid": pid}, timeout=60).get("return", {})
        if status.get("exited"):
            break
        time.sleep(1)
    out = base64.b64decode(status.get("out-data", "")).decode("latin-1")
    check("guest-exec", status.get("exited") is True and status.get("exitcode") == 0 and "DOS64" in out,
          "exit code %s, %r" % (status.get("exitcode"), out.strip()))

    a = agent.ask("guest-exec", {"path": "TYPE", "arg": ["C:\\QGATEST.TXT"], "capture-output": "separated",
                                 "input-data": base64.b64encode(b"unused").decode()})
    pid = a.get("return", {}).get("pid")
    status = agent.ask("guest-exec-status", {"pid": pid}, timeout=60).get("return", {})
    err = base64.b64decode(status.get("out-data", "")) + base64.b64decode(status.get("err-data", ""))
    err = err.decode("latin-1")
    check("guest-exec failing", status.get("exited") is True and status.get("exitcode") != 0,
          "exit code %s, %r" % (status.get("exitcode"), err.strip()))

    # The socket stays open until QEMU closes it as the machine switches off, as libvirt keeps it: QEMU drops what a
    # client sent and the serial port has not taken yet once the client goes.
    agent.ask("guest-shutdown", {"mode": "powerdown"}, answer=False)
    agent.sock.settimeout(120)
    try:
        while agent.sock.recv(4096):
            pass
    except OSError:
        pass
    check("guest-shutdown", True, "sent")

    print("qga.py: %d check%s failed" % (failures, "" if failures == 1 else "s"))
    return 1 if failures else 0

if __name__ == "__main__":
    sys.exit(main())