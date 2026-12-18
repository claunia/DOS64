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
# A TELNET server for TELNET's test, on the host's 127.0.0.1 port 2323 (or the first argument), which the VM reaches
# as 10.0.2.2. It runs no shell: it negotiates (WILL ECHO, WILL SGA, DO TTYPE, DO NAWS), asks for every terminal
# type the client offers, then draws a test screen in xterm's sequences (the 16 colours, bold and reverse, UTF-8 and
# DEC line drawing, accents, a scrolling region, the alternate screen) and shows each key typed as the bytes it sent,
# in a scrolling region, until Q. A cursor position request checks the client's answers. Stop it with Ctrl+C.

import socket
import sys
import threading

IAC, DONT, DO, WONT, WILL, SB, SE = 255, 254, 253, 252, 251, 250, 240
ECHO, SGA, TTYPE, NAWS = 1, 3, 24, 31

class Session:
    def __init__(self, connection):
        self.c = connection
        self.types = []
        self.size = None
        self.reply = b""
        self.state = "data"
        self.sb = b""
        self.data = b""

    def send(self, text):
        self.c.sendall(text.encode() if isinstance(text, str) else text)

    def feed(self, chunk):
        for b in chunk:
            if self.state == "data":
                if b == IAC:
                    self.state = "iac"
                else:
                    self.data += bytes([b])
            elif self.state == "iac":
                self.state = {WILL: "will", WONT: "wont", DO: "do", DONT: "dont", SB: "sb"}.get(b, "data")
                if b == IAC:
                    self.data += b"\xff"
                if b == SB:
                    self.sb = b""
            elif self.state in ("will", "wont", "do", "dont"):
                if self.state == "will" and b == TTYPE:
                    self.send(bytes([IAC, SB, TTYPE, 1, IAC, SE]))
                self.state = "data"
            elif self.state == "sb":
                if b == IAC:
                    self.state = "sb_iac"
                else:
                    self.sb += bytes([b])
            elif self.state == "sb_iac":
                if b == SE:
                    self.subnegotiation()
                    self.state = "data"
                else:
                    self.sb += bytes([b])
                    self.state = "sb"

    def subnegotiation(self):
        if self.sb[:2] == bytes([TTYPE, 0]):
            name = self.sb[2:].decode(errors="replace")
            if name not in self.types:
                self.types.append(name)
                self.send(bytes([IAC, SB, TTYPE, 1, IAC, SE]))
        elif self.sb[:1] == bytes([NAWS]) and len(self.sb) >= 5:
            self.size = (self.sb[1] << 8 | self.sb[2], self.sb[3] << 8 | self.sb[4])

    def read(self, seconds):
        self.c.settimeout(seconds)
        try:
            chunk = self.c.recv(4096)
        except socket.timeout:
            return True
        if not chunk:
            return False
        self.feed(chunk)
        return True

    def run(self):
        self.send(bytes([IAC, WILL, ECHO, IAC, WILL, SGA, IAC, DO, TTYPE, IAC, DO, NAWS]))
        for _ in range(10):
            self.read(0.2)
        self.data = b""
        columns, rows = self.size or (80, 25)
        e = "\033["
        out = [e + "0m" + e + "2J" + e + "H", e + "1;37;44m" + " DOS64 TELNET test ".center(columns) + e + "0m\r\n"]
        out.append("Terminal types: %s   Size: %sx%s\r\n" % (", ".join(self.types) or "none", columns, rows))
        out.append("Colours: " + "".join("%s%dm %d %s0m" % (e, 40 + i, i, e) for i in range(8)) + "\r\n")
        out.append("Bright:  " + "".join("%s%dm %d %s0m" % (e, 100 + i, i + 8, e) for i in range(8)) + "\r\n")
        out.append("Text: " + e + "1mbold" + e + "0m " + e + "7mreverse" + e + "0m " + e + "31;1mred" + e +
                   "0m " + e + "38;5;46m256-green" + e + "0m " + e + "38;2;255;255;0mtrue-yellow" + e + "0m\r\n")
        out.append("UTF-8: ┌──┐ ╭─╮ ╔═╗ café ñ ½ "
                   "€ → █▓▒░\r\n")
        out.append("UTF-8: └──┘ ╰─╯ ╚═╝\r\n")
        out.append("DEC:   \033(0lqqk\033(B  \033(0x\033(B  \033(0mqqj\033(B\r\n")
        out.append(e + "6n")
        self.send("".join(out))
        for _ in range(5):
            self.read(0.2)
        report = self.data
        self.data = b""
        self.send("Cursor report: %r\r\n" % report)
        self.send("Keys (Q ends):\r\n")
        self.send(e + "%d;%dr" % (12, rows) + e + "%d;1H" % rows)
        while True:
            if not self.read(30):
                return
            keys, self.data = self.data, b""
            if not keys:
                continue
            self.send("\r\n%r" % keys)
            if keys.strip().lower() == b"q":
                self.send(e + "r" + e + "%d;1H\r\nBye.\r\n" % rows)
                return

def serve(connection):
    try:
        Session(connection).run()
    finally:
        connection.close()

port = int(sys.argv[1]) if len(sys.argv) > 1 else 2323
listener = socket.socket()
listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
listener.bind(("127.0.0.1", port))
listener.listen(4)
print("TELNET test server on 127.0.0.1 port %d" % port, flush=True)
while True:
    connection, _ = listener.accept()
    threading.Thread(target=serve, args=(connection,), daemon=True).start()