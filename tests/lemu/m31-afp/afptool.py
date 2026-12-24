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
# A small AFP over TCP client for the host, to check the m31-afp scenario's servers without DOS64: DSI, FPGetSrvrInfo,
# FPLogin with every logon method a server of the scenario offers (No User Authent, Cleartxt Passwrd, Randnum
# exchange, 2-Way Randnum exchange, DHCAST128, DHX2), the volumes, a folder's names, and a file's data fork, resource
# fork and Finder information. Written from Apple's AFP Programming Guide and Reference and the DSI specification.
# DES and CAST-128 come from PyCryptodome (Crypto.Cipher), which /usr/bin/python3 has here.
#
# Usage: afptool.py status HOST[:PORT]
#        afptool.py volumes HOST[:PORT] UAM [USER PASSWORD]
#        afptool.py ls HOST[:PORT] UAM USER PASSWORD VOLUME [FOLDER]
#        afptool.py cat HOST[:PORT] UAM USER PASSWORD VOLUME FILE
#        afptool.py put HOST[:PORT] UAM USER PASSWORD VOLUME FILE HOSTFILE
#        afptool.py getmeta HOST[:PORT] UAM USER PASSWORD VOLUME FILE
#        afptool.py setmeta HOST[:PORT] UAM USER PASSWORD VOLUME FILE TYPE CREATOR RESOURCE-HOSTFILE
#
# UAM is guest, cleartxt, randnum, 2wayrandnum, dhx or dhx2, or the method's own name. Paths use "/" between names.
# AFP_VERSION (default: the newest the server offers of AFP3.4, AFP3.3, AFP3.2, AFP3.1, AFPX03, AFP2.2, AFPVersion
# 2.1) chooses the version; with AFP 2 names are Mac Roman long names (AFP_ENCODING changes it, e.g. shift_jis), with
# AFP 3 UTF-8.

import hashlib
import os
import secrets
import socket
import struct
import sys

from Crypto.Cipher import CAST, DES

UAMS = {
    "guest": "No User Authent",
    "cleartxt": "Cleartxt Passwrd",
    "randnum": "Randnum exchange",
    "2wayrandnum": "2-Way Randnum exchange",
    "dhx": "DHCAST128",
    "dhx2": "DHX2",
}
VERSIONS = ["AFP3.4", "AFP3.3", "AFP3.2", "AFP3.1", "AFPX03", "AFP2.2", "AFPVersion 2.1", "AFPVersion 2.0"]

DSI_CLOSE, DSI_COMMAND, DSI_GETSTATUS, DSI_OPEN, DSI_TICKLE, DSI_WRITE, DSI_ATTENTION = 1, 2, 3, 4, 5, 6, 8
FP_CLOSEVOL, FP_CLOSEFORK, FP_ENUMERATE, FP_GETFILEDIRPARMS, FP_GETSRVRPARMS = 2, 4, 9, 34, 16
FP_LOGIN, FP_LOGINCONT, FP_LOGOUT, FP_OPENVOL, FP_OPENFORK, FP_READ, FP_WRITE = 18, 19, 20, 24, 26, 27, 33
FP_SETFILEPARMS = 30
FP_READEXT, FP_WRITEEXT, FP_CREATEFILE, FP_ENUMERATEEXT2 = 60, 61, 7, 68
ERR_AUTHCONT = -5001
ROOT_DIR = 2
BIT_FINDERINFO, BIT_LONGNAME, BIT_DATALEN, BIT_RSRCLEN, BIT_UTF8NAME, BIT_EXTDATALEN, BIT_EXTRSRCLEN = 5, 6, 9, 10, \
    13, 11, 14

class AfpError(Exception):
    def __init__(self, what, code):
        super().__init__(f"{what}: AFP error {code}")
        self.code = code

def pstr(data):
    return bytes([len(data)]) + data

class Session:
    def __init__(self, host, port):
        self.sock = socket.create_connection((host, port), timeout=30)
        self.rid = 0
        self.version = None
        self.encoding = os.environ.get("AFP_ENCODING", "mac_roman")

    def close(self):
        try:
            self.dsi(DSI_CLOSE, b"", expect_reply=False)
        except OSError:
            pass
        self.sock.close()

    def recv(self, n):
        data = b""
        while len(data) < n:
            chunk = self.sock.recv(n - len(data))
            if not chunk:
                raise ConnectionError("the server closed the connection")
            data += chunk
        return data

    def dsi(self, command, payload, write_offset=0, expect_reply=True):
        self.rid = (self.rid + 1) & 0xFFFF
        rid = self.rid
        self.sock.sendall(struct.pack(">BBHIII", 0, command, rid, write_offset, len(payload), 0) + payload)
        if not expect_reply:
            return 0, b""
        while True:
            flags, cmd, reply_id, code, length, _ = struct.unpack(">BBHiII", self.recv(16))
            data = self.recv(length)
            if flags == 0:
                # The server's own requests: answer a tickle, ignore attentions.
                if cmd == DSI_TICKLE:
                    self.sock.sendall(struct.pack(">BBHIII", 0, DSI_TICKLE, reply_id, 0, 0, 0))
                continue
            if reply_id == rid:
                return code, data

    def afp(self, payload, what, ok=(0,), write_data=None):
        if write_data is None:
            code, data = self.dsi(DSI_COMMAND, payload)
        else:
            code, data = self.dsi(DSI_WRITE, payload + write_data, write_offset=len(payload))
        if code not in ok:
            raise AfpError(what, code)
        return code, data

    def open_session(self):
        code, _ = self.dsi(DSI_OPEN, bytes([1, 4]) + struct.pack(">I", 1024 * 1024))
        if code != 0:
            raise AfpError("DSIOpenSession", code)

    # Names: AFP 3's UTF-8 path type 3, or AFP 2's long names, type 2, in the server's Macintosh encoding.
    def afp3(self):
        return self.version.startswith("AFP3") or self.version == "AFPX03"

    def path(self, name):
        if self.afp3():
            raw = name.replace("/", "\0").encode("utf-8")
            return bytes([3]) + struct.pack(">IH", 0x08000103, len(raw)) + raw
        raw = name.replace("/", "\0").encode(self.encoding)
        return bytes([2]) + pstr(raw)

    def login(self, uam, user, password, versions, uams):
        uam = UAMS.get(uam, uam)
        # Servers spell the names their own way ("ClearTxt Passwrd" on Windows): take the server's spelling.
        uam = next((u for u in uams if u.lower() == uam.lower()), uam)
        self.version = next((v for v in VERSIONS if v in versions), None)
        self.version = os.environ.get("AFP_VERSION", self.version)
        head = bytes([FP_LOGIN]) + pstr(self.version.encode()) + pstr(uam.encode())
        name = pstr(user.encode(self.encoding)) if user else b""
        kind = uam.lower()
        if kind == "no user authent":
            self.afp(head, "FPLogin")
            return
        body = head + name
        if len(body) % 2:
            body += b"\0"
        pw = password.encode(self.encoding)
        if kind == "cleartxt passwrd":
            self.afp(body + pw[:8].ljust(8, b"\0"), "FPLogin")
        elif kind in ("randnum exchange", "2-way randnum exchange"):
            _, data = self.afp(head + name, "FPLogin", ok=(ERR_AUTHCONT,))
            sid, challenge = data[:2], data[2:10]
            key = pw[:8].ljust(8, b"\0")
            if kind.startswith("2-way"):
                key = bytes((b << 1) & 0xFF for b in key)
            des = DES.new(key, DES.MODE_ECB)
            cont = bytes([FP_LOGINCONT, 0]) + sid + des.encrypt(challenge)
            if kind.startswith("2-way"):
                mine = secrets.token_bytes(8)
                _, data = self.afp(cont + mine, "FPLoginCont")
                if data[:8] != des.encrypt(mine):
                    raise AfpError("2-Way Randnum: the server's answer is wrong", 0)
            else:
                self.afp(cont, "FPLoginCont")
        elif kind == "dhcast128":
            p = int.from_bytes(bytes.fromhex("BA2873DFB06057D43F2024744CEEE75B"), "big")
            ra = secrets.randbelow(p - 2) + 1
            ma = pow(7, ra, p).to_bytes(16, "big")
            _, data = self.afp(body + ma, "FPLogin", ok=(ERR_AUTHCONT,))
            sid, mb, crypted = data[:2], data[2:18], data[18:50]
            k = pow(int.from_bytes(mb, "big"), ra, p).to_bytes(16, "big")
            plain = CAST.new(k, CAST.MODE_CBC, iv=b"CJalbert").decrypt(crypted)
            nonce = (int.from_bytes(plain[:16], "big") + 1) % (1 << 128)
            reply = nonce.to_bytes(16, "big") + pw[:64].ljust(64, b"\0")
            self.afp(bytes([FP_LOGINCONT, 0]) + sid + CAST.new(k, CAST.MODE_CBC, iv=b"LWallace").encrypt(reply),
                     "FPLoginCont")
        elif kind == "dhx2":
            _, data = self.afp(head + name, "FPLogin", ok=(ERR_AUTHCONT,))
            sid = struct.unpack(">H", data[:2])[0]
            g = struct.unpack(">I", data[2:6])[0]
            length = struct.unpack(">H", data[6:8])[0]
            p = int.from_bytes(data[8:8 + length], "big")
            mb = int.from_bytes(data[8 + length:8 + 2 * length], "big")
            ra = secrets.randbelow(p - 2) + 1
            ma = pow(g, ra, p).to_bytes(length, "big")
            k = hashlib.md5(pow(mb, ra, p).to_bytes(length, "big")).digest()
            client_nonce = secrets.token_bytes(16)
            crypted = CAST.new(k, CAST.MODE_CBC, iv=b"LWallace").encrypt(client_nonce)
            _, data = self.afp(bytes([FP_LOGINCONT, 0]) + struct.pack(">H", sid) + ma + crypted, "FPLoginCont",
                               ok=(ERR_AUTHCONT,))
            sid = struct.unpack(">H", data[:2])[0]
            plain = CAST.new(k, CAST.MODE_CBC, iv=b"CJalbert").decrypt(data[2:34])
            if int.from_bytes(plain[:16], "big") != (int.from_bytes(client_nonce, "big") + 1) % (1 << 128):
                raise AfpError("DHX2: the server's nonce is wrong", 0)
            server_nonce = (int.from_bytes(plain[16:32], "big") + 1) % (1 << 128)
            reply = server_nonce.to_bytes(16, "big") + pw[:256].ljust(256, b"\0")
            self.afp(bytes([FP_LOGINCONT, 0]) + struct.pack(">H", sid) +
                     CAST.new(k, CAST.MODE_CBC, iv=b"LWallace").encrypt(reply), "FPLoginCont")
        else:
            raise AfpError(f"unknown logon method {uam}", 0)

    def volumes(self):
        _, data = self.afp(bytes([FP_GETSRVRPARMS, 0]), "FPGetSrvrParms")
        count, pos, names = data[4], 5, []
        for _ in range(count):
            flags, n = data[pos], data[pos + 1]
            names.append((flags, data[pos + 2:pos + 2 + n].decode(self.encoding, "replace")))
            pos += 2 + n
        return names

    def open_volume(self, name):
        _, data = self.afp(bytes([FP_OPENVOL, 0]) + struct.pack(">H", 0x20) + pstr(name.encode(self.encoding)),
                           "FPOpenVol")
        return struct.unpack(">H", data[2:4])[0]

    def name_field(self, params, offset):
        if self.afp3():
            n = struct.unpack(">H", params[offset + 4:offset + 6])[0]
            return params[offset + 6:offset + 6 + n].decode("utf-8", "replace")
        n = params[offset]
        return params[offset + 1:offset + 1 + n].decode(self.encoding, "replace")

    def parse_params(self, bitmap, params, isdir):
        """Reads the fields of a file's or folder's parameters in their bit order."""
        out, pos = {}, 0
        sizes = {0: 2, 1: 4, 2: 4, 3: 4, 4: 4, 5: 32, 6: 2, 7: 2, 8: 4, 9: 4, 10: 4, 11: 8, 12: 2, 13: 6, 14: 8, 15: 16}
        if isdir:
            sizes.update({9: 2, 10: 4, 11: 4, 12: 4})
        for bit in range(16):
            if not bitmap & (1 << bit):
                continue
            field = params[pos:pos + sizes[bit]]
            if bit in (6, 13):
                # Names are offsets to the name, from the start of the parameters.
                out[bit] = self.name_field(params, struct.unpack(">H", field[:2])[0])
            elif bit == 5:
                out[bit] = field
            else:
                out[bit] = int.from_bytes(field, "big")
            pos += sizes[bit]
        return out

    def name_bit(self):
        return BIT_UTF8NAME if self.afp3() else BIT_LONGNAME

    def listdir(self, vol, folder):
        files = (1 << self.name_bit()) | (1 << (BIT_EXTDATALEN if self.afp3() else BIT_DATALEN))
        dirs = 1 << self.name_bit()
        entries, start = [], 1
        while True:
            if self.afp3():
                req = bytes([FP_ENUMERATEEXT2, 0]) + struct.pack(">HIHHHII", vol, ROOT_DIR, files, dirs, 100, start,
                                                                   65536) + self.path(folder)
            else:
                req = bytes([FP_ENUMERATE, 0]) + struct.pack(">HIHHHHH", vol, ROOT_DIR, files, dirs, 100, start,
                                                               8192) + self.path(folder)
            code, data = self.afp(req, "FPEnumerate", ok=(0, -5018))
            if code == -5018:
                break
            count, pos = struct.unpack(">H", data[4:6])[0], 6
            for _ in range(count):
                if self.afp3():
                    size, isdir = struct.unpack(">H", data[pos:pos + 2])[0], data[pos + 2] & 0x80
                    params = data[pos + 4:pos + size]
                else:
                    size, isdir = data[pos], data[pos + 1] & 0x80
                    params = data[pos + 2:pos + size]
                fields = self.parse_params(dirs if isdir else files, params, isdir)
                name = fields[self.name_bit()]
                length = fields.get(BIT_EXTDATALEN, fields.get(BIT_DATALEN, 0))
                entries.append((name, bool(isdir), length))
                pos += size
            start += count
        return entries

    def params(self, vol, name, bitmap):
        req = bytes([FP_GETFILEDIRPARMS, 0]) + struct.pack(">HIHH", vol, ROOT_DIR, bitmap, 0) + self.path(name)
        _, data = self.afp(req, "FPGetFileDirParms")
        return self.parse_params(bitmap, data[6:], False)

    def open_fork(self, vol, name, resource, mode):
        req = bytes([FP_OPENFORK, 0x80 if resource else 0]) + struct.pack(">HIHH", vol, ROOT_DIR, 0, mode) + \
            self.path(name)
        _, data = self.afp(req, "FPOpenFork")
        return struct.unpack(">H", data[2:4])[0]

    def read_fork(self, fork):
        out = b""
        while True:
            if self.afp3():
                req = bytes([FP_READEXT, 0]) + struct.pack(">HQQ", fork, len(out), 65536)
            else:
                req = bytes([FP_READ, 0]) + struct.pack(">HIIBB", fork, len(out), 65536, 0, 0)
            code, data = self.afp(req, "FPRead", ok=(0, -5009))
            out += data
            if code == -5009 or not data:
                return out

    def write_fork(self, fork, data):
        pos = 0
        while pos < len(data):
            chunk = data[pos:pos + 65536]
            if self.afp3():
                req = bytes([FP_WRITEEXT, 0]) + struct.pack(">HQQ", fork, pos, len(chunk))
            else:
                req = bytes([FP_WRITE, 0]) + struct.pack(">HII", fork, pos, len(chunk))
            self.afp(req, "FPWrite", write_data=chunk)
            pos += len(chunk)

    def close_fork(self, fork):
        self.afp(bytes([FP_CLOSEFORK, 0]) + struct.pack(">H", fork), "FPCloseFork")

    def create_file(self, vol, name):
        self.afp(bytes([FP_CREATEFILE, 0x80]) + struct.pack(">HI", vol, ROOT_DIR) + self.path(name), "FPCreateFile",
                 ok=(0,))

    def set_finder_info(self, vol, name, info):
        req = bytes([FP_SETFILEPARMS, 0]) + struct.pack(">HIH", vol, ROOT_DIR, 1 << BIT_FINDERINFO) + self.path(name)
        if len(req) % 2:
            req += b"\0"
        self.afp(req + info, "FPSetFileParms")

    def logout(self):
        self.afp(bytes([FP_LOGOUT, 0]), "FPLogout")

def server_info(host, port):
    s = Session(host, port)
    code, data = s.dsi(DSI_GETSTATUS, bytes([15, 0]))
    s.sock.close()
    if code != 0 or len(data) < 11:
        raise AfpError("FPGetSrvrInfo: no answer", code)
    machine_off, versions_off, uams_off, _, flags = struct.unpack(">HHHHH", data[:10])

    def pstrings(off):
        count, pos, out = data[off], off + 1, []
        for _ in range(count):
            out.append(data[pos + 1:pos + 1 + data[pos]].decode("mac_roman"))
            pos += 1 + data[pos]
        return out

    info = {
        "name": data[11:11 + data[10]].decode(os.environ.get("AFP_ENCODING", "mac_roman"), "replace"),
        "machine": data[machine_off + 1:machine_off + 1 + data[machine_off]].decode("mac_roman"),
        "versions": pstrings(versions_off),
        "uams": pstrings(uams_off),
        "flags": flags,
    }
    return info

def connect(target, uam, user, password):
    host, _, port = target.partition(":")
    port = int(port or 548)
    info = server_info(host, port)
    s = Session(host, port)
    s.open_session()
    s.login(uam, user, password, info["versions"], info["uams"])
    return s

def main(argv):
    if len(argv) < 3:
        sys.stderr.write(open(__file__, encoding="utf-8").read().split("# Usage: ")[1].split("\n\n")[0])
        return 2
    cmd, target = argv[1], argv[2]
    host, _, port = target.partition(":")
    if cmd == "status":
        info = server_info(host, int(port or 548))
        print(f"server {info['name']}, {info['machine']}, flags {info['flags']:#06x}")
        print("versions: " + ", ".join(info["versions"]))
        print("logon methods: " + ", ".join(info["uams"]))
        return 0
    uam = argv[3]
    user, password = (argv[4], argv[5]) if len(argv) > 5 else ("", "")
    s = connect(target, uam, user, password)
    who = "guest" if UAMS.get(uam, uam) == UAMS["guest"] else user
    sys.stderr.write(f"logged on with {UAMS.get(uam, uam)} as {who}, {s.version}\n")
    try:
        if cmd == "volumes":
            for flags, name in s.volumes():
                print(f"volume {name}" + (" (password)" if flags & 0x80 else ""))
            return 0
        vol = s.open_volume(argv[6])
        if cmd == "ls":
            for name, isdir, length in s.listdir(vol, argv[7] if len(argv) > 7 else ""):
                print(f"{'<DIR>' if isdir else length:>12}  {name}")
        elif cmd == "cat":
            fork = s.open_fork(vol, argv[7], False, 1)
            sys.stdout.buffer.write(s.read_fork(fork))
            s.close_fork(fork)
        elif cmd == "put":
            try:
                s.create_file(vol, argv[7])
            except AfpError:
                pass
            fork = s.open_fork(vol, argv[7], False, 3)
            with open(argv[8], "rb") as f:
                s.write_fork(fork, f.read())
            s.close_fork(fork)
        elif cmd == "getmeta":
            fields = s.params(vol, argv[7], (1 << BIT_FINDERINFO))
            info = fields[BIT_FINDERINFO]
            fork = s.open_fork(vol, argv[7], True, 1)
            rsrc = s.read_fork(fork)
            s.close_fork(fork)
            print(f"type {info[0:4].decode('mac_roman')!r} creator {info[4:8].decode('mac_roman')!r} "
                  f"finder flags {struct.unpack('>H', info[8:10])[0]:#06x}")
            print(f"resource fork {len(rsrc)} bytes, md5 {hashlib.md5(rsrc).hexdigest()}")
        elif cmd == "setmeta":
            info = argv[8].encode("mac_roman").ljust(4)[:4] + argv[9].encode("mac_roman").ljust(4)[:4]
            s.set_finder_info(vol, argv[7], info.ljust(32, b"\0"))
            fork = s.open_fork(vol, argv[7], True, 3)
            with open(argv[10], "rb") as f:
                s.write_fork(fork, f.read())
            s.close_fork(fork)
        else:
            sys.stderr.write(f"afptool.py: unknown command {cmd}\n")
            return 2
        s.afp(bytes([FP_CLOSEVOL, 0]) + struct.pack(">H", vol), "FPCloseVol")
        s.logout()
    finally:
        s.close()
    return 0

if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except (AfpError, OSError) as e:
        sys.stderr.write(f"afptool.py: {e}\n")
        sys.exit(1)