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
# Drives the pmset scenario's virtual machine through QEMU's monitor: waits for the screen to go black and the disk to
# be put on standby, shows the screen again with a key, and types the PMSET commands whose output run.sh checks.

import argparse
import os
import re
import socket
import sys
import time

KEYS = {' ': 'spc', '/': 'slash', '\\': 'backslash', '.': 'dot', '\n': 'ret', '-': 'minus', ':': 'shift-semicolon',
        '>': 'shift-dot'}

class Monitor:
    """QEMU's human monitor on a Unix socket."""

    def __init__(self, path):
        for _ in range(100):
            try:
                self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.sock.connect(path)
                break
            except OSError:
                time.sleep(0.2)
        else:
            raise SystemExit('cannot reach the monitor at ' + path)

        self.read_prompt()

    def read_prompt(self):
        data = b''
        while not data.endswith(b'(qemu) '):
            chunk = self.sock.recv(4096)
            if not chunk:
                break
            data += chunk
        return data.decode(errors='replace')

    def command(self, text):
        self.sock.sendall(text.encode() + b'\n')
        return self.read_prompt()

    def key(self, name):
        self.command('sendkey ' + name)
        time.sleep(0.08)

    def type(self, text):
        for c in text:
            if c.isalpha():
                self.key(('shift-' if c.isupper() else '') + c.lower())
            elif c.isdigit():
                self.key(c)
            else:
                self.key(KEYS[c])

def wait_for(path, pattern, seconds):
    """Waits until the file at path matches pattern; false after seconds."""
    end = time.time() + seconds
    while time.time() < end:
        try:
            with open(path, 'rb') as f:
                if re.search(pattern, f.read().decode(errors='replace')):
                    return True
        except OSError:
            pass
        time.sleep(1)
    return False

def black(monitor, path):
    """Whether the screen is all black, from a screendump."""
    if os.path.exists(path):
        os.remove(path)
    monitor.command('screendump ' + path)
    with open(path, 'rb') as f:
        data = f.read()
    # P6, width, height, 255, then the pixels.
    fields = data.split(b'\n', 3)
    return not any(fields[3])

def report(ok, what):
    print(('PASS ' if ok else 'FAIL ') + what)
    return ok

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--monitor', required=True)
    parser.add_argument('--serial', required=True)
    parser.add_argument('--trace', required=True)
    parser.add_argument('--state', required=True)
    args = parser.parse_args()

    monitor = Monitor(args.monitor)
    dump = os.path.join(args.state, 'pmset-screen.ppm')
    ok = True

    # Start-up takes up to two minutes without KVM; then a minute without a key.
    ok &= report(wait_for(args.serial, r'\[power\] the monitor is blank', 300), 'the monitor went blank after a minute')
    ok &= report(black(monitor, dump), 'the screen is black')
    ok &= report(wait_for(args.trace, r'cmd 0xe0', 120), 'the disk was sent STANDBY IMMEDIATE')
    ok &= report(wait_for(args.trace, r'command 27 ', 30), 'the USB disk was sent START STOP UNIT')
    ok &= report(wait_for(args.serial, r'(?s)(\[power\] \w+: on standby.*){2}', 5),
                 'the kernel put both disks on standby')

    # A key shows the screen again, and is not typed: ECHO's line after it runs as typed.
    monitor.key('x')
    time.sleep(2)
    ok &= report(not black(monitor, dump), 'a key showed the screen again')

    monitor.type('ECHO WOKE>C:\\WOKE.TXT\n')
    time.sleep(3)
    monitor.type('PMSET>C:\\SHOW.TXT\n')
    time.sleep(5)
    monitor.type('PMSET /SLEEP:5>C:\\SLEEP.TXT\n')
    time.sleep(5)
    monitor.type('PMSET /DISK:2 /MONITOR:3 /OFF:1>C:\\SET.TXT\n')
    time.sleep(5)

    return 0 if ok else 1

if __name__ == '__main__':
    sys.exit(main())