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
# A user-space NFS client and portmapper for the host side of the M31 NFS scenario, written from the RFCs, which needs
# no root: Linux's own NFS client mounts only as root.
#
# Usage:
#   nfstool.py portmap HOST:PORT ADDRESS PROG:VERS:PORT...  serve a portmapper (RFC 1833, versions 2 to 4, over TCP)
#                                                         answering for the programs given, at ADDRESS (the address
#                                                         the client reaches the servers at), until stopped
#   nfstool.py getport HOST:PORT PROG VERS                ask a portmapper for a program's TCP port
#   nfstool.py ping HOST:PORT PROG VERS                   call a program's NULL procedure
#   nfstool.py push HOST:PORT EXPORT SRCDIR [OWNERS]      copy a host folder into an NFSv3 export, with its modes,
#                                                         owners, times and symbolic links; OWNERS, lines of "path
#                                                         uid gid", gives some files other owners
#   nfstool.py pull HOST:PORT EXPORT DSTDIR               copy an NFSv3 export into a host folder, with its modes
#   nfstool.py check3 HOST:PORT EXPORT FILE               MOUNT v3's EXPORT and MNT, READDIRPLUS and READ of FILE
#   nfstool.py check4 HOST:PORT MINOR PATH FILE           NFSv4.MINOR (0, 1 or 2): READDIR of PATH, READ of FILE
#   nfstool.py checklock HOST:PORT NLMPORT EXPORT FILE    NLM's non-monitored locks between two owners
#   nfstool.py lock HOST:PORT NLMPORT EXPORT FILE START LENGTH
#                                                       take an NLM lock as the owner "host", which stays
#   nfstool.py unlock HOST:PORT NLMPORT EXPORT FILE START LENGTH
#                                                       let that lock go
#
# HOST:PORT serves both MOUNT and NFS, as unfs3 does; HOST:NFSPORT,MOUNTPORT names a MOUNT on a port of its own, as
# ganesha's is (NFSv4 needs no MOUNT, and checklock takes NLM's port apart). Requests carry AUTH_SYS with uid 0,
# which the exports take as root (no_root_squash), so that push can give files any owner.

import os
import socket
import stat
import struct
import sys
import threading

AUTH_NONE = 0
AUTH_SYS = 1
PMAP_PROG = 100000
NFS_PROG = 100003
MOUNT_PROG = 100005
NLM_PROG = 100021

class Packer:
    def __init__(self):
        self.parts = []

    def u32(self, v):
        self.parts.append(struct.pack('>I', v & 0xffffffff))

    def i32(self, v):
        self.parts.append(struct.pack('>i', v))

    def u64(self, v):
        self.parts.append(struct.pack('>Q', v))

    def fixed(self, data):
        self.parts.append(data + b'\0' * (-len(data) % 4))

    def opaque(self, data):
        self.u32(len(data))
        self.fixed(data)

    def string(self, s):
        self.opaque(s.encode() if isinstance(s, str) else s)

    def data(self):
        return b''.join(self.parts)

class Unpacker:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def u32(self):
        v = struct.unpack_from('>I', self.data, self.pos)[0]
        self.pos += 4
        return v

    def i32(self):
        v = struct.unpack_from('>i', self.data, self.pos)[0]
        self.pos += 4
        return v

    def u64(self):
        v = struct.unpack_from('>Q', self.data, self.pos)[0]
        self.pos += 8
        return v

    def fixed(self, n):
        v = self.data[self.pos:self.pos + n]
        self.pos += n + (-n % 4)
        return v

    def opaque(self):
        return self.fixed(self.u32())

    def string(self):
        return self.opaque().decode('utf-8', 'replace')

def read_record(sock):
    """Reads one RPC record, its fragments joined (RFC 5531's record marking)."""
    record = b''
    while True:
        header = recv_exact(sock, 4)
        if header is None:
            return None
        mark = struct.unpack('>I', header)[0]
        fragment = recv_exact(sock, mark & 0x7fffffff)
        if fragment is None:
            return None
        record += fragment
        if mark & 0x80000000:
            return record

def recv_exact(sock, n):
    data = b''
    while len(data) < n:
        chunk = sock.recv(n - len(data))
        if not chunk:
            return None
        data += chunk
    return data

def send_record(sock, data):
    sock.sendall(struct.pack('>I', 0x80000000 | len(data)) + data)

class RpcError(Exception):
    pass

class RpcClient:
    def __init__(self, address, prog, vers, uid=0, gid=0):
        host, port = address.rsplit(':', 1)
        self.sock = socket.create_connection((host, int(port)))
        self.prog = prog
        self.vers = vers
        self.xid = int.from_bytes(os.urandom(4), 'big')
        cred = Packer()
        cred.u32(0)
        cred.string('dos64-host')
        cred.u32(uid)
        cred.u32(gid)
        cred.u32(1)
        cred.u32(gid)
        self.cred = cred.data()

    def call(self, proc, args=b'', prog=None, vers=None):
        self.xid = (self.xid + 1) & 0xffffffff
        p = Packer()
        p.u32(self.xid)
        p.u32(0)
        p.u32(2)
        p.u32(prog or self.prog)
        p.u32(vers or self.vers)
        p.u32(proc)
        p.u32(AUTH_SYS)
        p.opaque(self.cred)
        p.u32(AUTH_NONE)
        p.opaque(b'')
        send_record(self.sock, p.data() + args)
        while True:
            reply = read_record(self.sock)
            if reply is None:
                raise RpcError('connection closed')
            u = Unpacker(reply)
            if u.u32() == self.xid:
                break
        if u.u32() != 1:
            raise RpcError('not a reply')
        if u.u32() != 0:
            raise RpcError('call denied')
        u.u32()
        u.opaque()
        accept = u.u32()
        if accept != 0:
            raise RpcError(f'call not accepted: accept_stat {accept}')
        return u

    def close(self):
        self.sock.close()

# NFSv3 (RFC 1813) and MOUNT v3

def unpack_fattr3(u):
    a = {'type': u.u32(), 'mode': u.u32(), 'nlink': u.u32(), 'uid': u.u32(), 'gid': u.u32(), 'size': u.u64()}
    u.u64()
    u.u32()
    u.u32()
    u.u64()
    a['fileid'] = u.u64()
    a['atime'] = (u.u32(), u.u32())
    a['mtime'] = (u.u32(), u.u32())
    u.u32()
    u.u32()
    return a

def unpack_post_op_attr(u):
    return unpack_fattr3(u) if u.u32() else None

def skip_wcc(u):
    if u.u32():
        u.u64()
        u.fixed(16)
    unpack_post_op_attr(u)

def pack_sattr3(p, mode=None, uid=None, gid=None, size=None, atime=None, mtime=None):
    for value in (mode, uid, gid):
        p.u32(value is not None)
        if value is not None:
            p.u32(value)
    p.u32(size is not None)
    if size is not None:
        p.u64(size)
    for value in (atime, mtime):
        if value is None:
            p.u32(0)
        else:
            p.u32(2)
            p.u32(value[0])
            p.u32(value[1])

class Nfs3Error(Exception):
    pass

def split_address(address):
    """HOST:PORT, or HOST:NFSPORT,MOUNTPORT for a server whose MOUNT has a port of its own: (NFS's, MOUNT's)."""
    host, ports = address.rsplit(':', 1)
    nfs_port, _, mount_port = ports.partition(',')
    return f'{host}:{nfs_port}', f'{host}:{mount_port or nfs_port}'

class Nfs3:
    def __init__(self, address, export):
        address, mount_address = split_address(address)
        mnt = RpcClient(mount_address, MOUNT_PROG, 3)
        p = Packer()
        p.string(export)
        u = mnt.call(1, p.data())
        status = u.u32()
        if status != 0:
            raise Nfs3Error(f'MNT {export}: status {status}')
        self.root = u.opaque()
        mnt.close()
        self.rpc = RpcClient(address, NFS_PROG, 3)

    def check(self, u, what):
        status = u.u32()
        if status != 0:
            raise Nfs3Error(f'{what}: NFS3 status {status}')

    def lookup(self, dirfh, name):
        p = Packer()
        p.opaque(dirfh)
        p.string(name)
        u = self.rpc.call(3, p.data())
        self.check(u, f'LOOKUP {name}')
        fh = u.opaque()
        return fh, unpack_post_op_attr(u)

    def walk(self, path):
        fh = self.root
        for name in [n for n in path.split('/') if n]:
            fh = self.lookup(fh, name)[0]
        return fh

    def setattr(self, fh, **attrs):
        p = Packer()
        p.opaque(fh)
        pack_sattr3(p, **attrs)
        p.u32(0)
        u = self.rpc.call(2, p.data())
        self.check(u, 'SETATTR')

    def create(self, dirfh, name, mode):
        p = Packer()
        p.opaque(dirfh)
        p.string(name)
        p.u32(0)
        pack_sattr3(p, mode=mode)
        u = self.rpc.call(8, p.data())
        self.check(u, f'CREATE {name}')
        if not u.u32():
            return self.lookup(dirfh, name)[0]
        return u.opaque()

    def mkdir(self, dirfh, name, mode):
        p = Packer()
        p.opaque(dirfh)
        p.string(name)
        pack_sattr3(p, mode=mode)
        u = self.rpc.call(9, p.data())
        self.check(u, f'MKDIR {name}')
        if not u.u32():
            return self.lookup(dirfh, name)[0]
        return u.opaque()

    def symlink(self, dirfh, name, target):
        p = Packer()
        p.opaque(dirfh)
        p.string(name)
        pack_sattr3(p)
        p.string(target)
        u = self.rpc.call(10, p.data())
        self.check(u, f'SYMLINK {name}')
        if not u.u32():
            return self.lookup(dirfh, name)[0]
        return u.opaque()

    def readlink(self, fh):
        p = Packer()
        p.opaque(fh)
        u = self.rpc.call(5, p.data())
        self.check(u, 'READLINK')
        unpack_post_op_attr(u)
        return u.string()

    def write(self, fh, offset, data):
        p = Packer()
        p.opaque(fh)
        p.u64(offset)
        p.u32(len(data))
        p.u32(2)
        p.opaque(data)
        u = self.rpc.call(7, p.data())
        self.check(u, 'WRITE')
        skip_wcc(u)
        return u.u32()

    def read(self, fh, offset, count):
        p = Packer()
        p.opaque(fh)
        p.u64(offset)
        p.u32(count)
        u = self.rpc.call(6, p.data())
        self.check(u, 'READ')
        unpack_post_op_attr(u)
        u.u32()
        eof = u.u32()
        return u.opaque(), eof

    def read_all(self, fh):
        data = b''
        while True:
            chunk, eof = self.read(fh, len(data), 65536)
            data += chunk
            if eof or not chunk:
                return data

    def readdirplus(self, dirfh):
        entries = []
        cookie = 0
        verf = b'\0' * 8
        while True:
            p = Packer()
            p.opaque(dirfh)
            p.u64(cookie)
            p.fixed(verf)
            p.u32(8192)
            p.u32(32768)
            u = self.rpc.call(17, p.data())
            status = u.u32()
            if status == 10004 and cookie == 0:
                return self.readdir(dirfh)
            if status != 0:
                raise Nfs3Error(f'READDIRPLUS: NFS3 status {status}')
            unpack_post_op_attr(u)
            verf = u.fixed(8)
            while u.u32():
                u.u64()
                name = u.string()
                cookie = u.u64()
                attrs = unpack_post_op_attr(u)
                fh = u.opaque() if u.u32() else None
                if name not in ('.', '..'):
                    entries.append((name, fh, attrs))
            if u.u32():
                return entries

    def readdir(self, dirfh):
        """READDIR and a LOOKUP of each name, for servers without READDIRPLUS, as unfs3 is."""
        names = []
        cookie = 0
        verf = b'\0' * 8
        while True:
            p = Packer()
            p.opaque(dirfh)
            p.u64(cookie)
            p.fixed(verf)
            p.u32(8192)
            u = self.rpc.call(16, p.data())
            self.check(u, 'READDIR')
            unpack_post_op_attr(u)
            verf = u.fixed(8)
            while u.u32():
                u.u64()
                name = u.string()
                cookie = u.u64()
                if name not in ('.', '..'):
                    names.append(name)
            if u.u32():
                break
        return [(name, *self.lookup(dirfh, name)) for name in names]

def mount_exports(address):
    mnt = RpcClient(split_address(address)[1], MOUNT_PROG, 3)
    u = mnt.call(5)
    exports = []
    while u.u32():
        exports.append(u.string())
        while u.u32():
            u.string()
    mnt.close()
    return exports

def read_owners(path):
    owners = {}
    if path:
        with open(path) as f:
            for line in f:
                fields = line.rsplit(None, 2)
                if len(fields) == 3 and not line.startswith('#'):
                    owners[fields[0].strip('/')] = (int(fields[1]), int(fields[2]))
    return owners

def push(nfs, dirfh, src, rel, owners):
    for name in sorted(os.listdir(src)):
        path = os.path.join(src, name)
        relpath = f'{rel}/{name}' if rel else name
        st = os.lstat(path)
        mode = stat.S_IMODE(st.st_mode)
        if stat.S_ISDIR(st.st_mode):
            fh = nfs.mkdir(dirfh, name, 0o755)
            push(nfs, fh, path, relpath, owners)
        elif stat.S_ISREG(st.st_mode):
            fh = nfs.create(dirfh, name, 0o644)
            with open(path, 'rb') as f:
                offset = 0
                while chunk := f.read(65536):
                    nfs.write(fh, offset, chunk)
                    offset += len(chunk)
        elif stat.S_ISLNK(st.st_mode):
            nfs.symlink(dirfh, name, os.readlink(path))
            continue
        else:
            continue
        uid, gid = owners.get(relpath, (st.st_uid, st.st_gid))
        nfs.setattr(fh, mode=mode, uid=uid, gid=gid, atime=(int(st.st_atime), 0), mtime=(int(st.st_mtime), 0))

def pull(nfs, dirfh, dst):
    os.makedirs(dst, exist_ok=True)
    for name, fh, attrs in nfs.readdirplus(dirfh):
        if fh is None:
            fh, attrs = nfs.lookup(dirfh, name)
        path = os.path.join(dst, name)
        if attrs['type'] == 2:
            pull(nfs, fh, path)
        elif attrs['type'] == 1:
            with open(path, 'wb') as f:
                f.write(nfs.read_all(fh))
            os.utime(path, (attrs['atime'][0], attrs['mtime'][0]))
            os.chmod(path, attrs['mode'] & 0o7777)
        elif attrs['type'] == 5:
            os.symlink(nfs.readlink(fh), path)

def check3(address, export, name):
    print('EXPORT:', ' '.join(mount_exports(address)))
    nfs = Nfs3(address, export)
    for entry, fh, attrs in nfs.readdirplus(nfs.root):
        print(f'{attrs["mode"]:07o} {attrs["uid"]:6} {attrs["gid"]:6} {attrs["size"]:10} {entry}')
    data = nfs.read_all(nfs.walk(name))
    print(f'READ {name}: {len(data)} bytes: {data[:60]!r}')

# NFSv4.0, 4.1 and 4.2 (RFC 7530, RFC 8881)

OP_GETATTR = 9
OP_GETFH = 10
OP_LOOKUP = 15
OP_PUTROOTFH = 24
OP_READ = 25
OP_READDIR = 26
OP_EXCHANGE_ID = 42
OP_CREATE_SESSION = 43
OP_DESTROY_SESSION = 44
OP_SEQUENCE = 53
OP_DESTROY_CLIENTID = 57
OP_RECLAIM_COMPLETE = 58

class Nfs4:
    def __init__(self, address, minor):
        self.rpc = RpcClient(address, NFS_PROG, 4)
        self.minor = minor
        self.session = None
        self.seq = 1
        if minor > 0:
            self.open_session()

    def compound(self, ops):
        """Sends ops, a list of (opcode, packed arguments); returns the unpacker after the last result's status."""
        p = Packer()
        p.string('dos64')
        p.u32(self.minor)
        if self.session:
            ops = [(OP_SEQUENCE, self.sequence_args())] + ops
        p.u32(len(ops))
        for op, args in ops:
            p.u32(op)
            p.fixed(args)
        u = self.rpc.call(1, p.data())
        status = u.u32()
        u.string()
        u.u32()
        if self.session:
            u.u32()
            if u.u32() != 0:
                raise Nfs3Error(f'SEQUENCE: status {status}')
            u.fixed(16)
            u.fixed(20)
            self.seq += 1
        if status != 0:
            raise Nfs3Error(f'COMPOUND: NFS4 status {status}')
        return u

    def sequence_args(self):
        p = Packer()
        p.fixed(self.session)
        p.u32(self.seq)
        p.u32(0)
        p.u32(0)
        p.u32(0)
        return p.data()

    def open_session(self):
        p = Packer()
        p.fixed(os.urandom(8))
        p.opaque(b'dos64-host-' + os.urandom(4).hex().encode())
        p.u32(0)
        p.u32(0)
        p.u32(0)
        u = self.compound([(OP_EXCHANGE_ID, p.data())])
        u.u32()
        u.u32()
        self.clientid = u.u64()
        sequence = u.u32()
        p = Packer()
        p.u64(self.clientid)
        p.u32(sequence)
        p.u32(0)
        for _ in range(2):
            for value in (0, 1048576, 1048576, 8192, 16, 1):
                p.u32(value)
            p.u32(0)
        p.u32(0x40000000)
        p.u32(1)
        p.u32(AUTH_NONE)
        u = self.compound([(OP_CREATE_SESSION, p.data())])
        u.u32()
        u.u32()
        self.session = u.fixed(16)
        p = Packer()
        p.u32(0)
        self.compound([(OP_RECLAIM_COMPLETE, p.data())])

    def close(self):
        if self.session:
            session = self.session
            self.session = None
            p = Packer()
            p.fixed(session)
            self.compound([(OP_DESTROY_SESSION, p.data())])
            p = Packer()
            p.u64(self.clientid)
            self.compound([(OP_DESTROY_CLIENTID, p.data())])
        self.rpc.close()

    def path_ops(self, path):
        ops = [(OP_PUTROOTFH, b'')]
        for name in [n for n in path.split('/') if n]:
            p = Packer()
            p.string(name)
            ops.append((OP_LOOKUP, p.data()))
        return ops

    def readdir(self, path):
        names = []
        cookie = 0
        verf = b'\0' * 8
        while True:
            p = Packer()
            p.u64(cookie)
            p.fixed(verf)
            p.u32(8192)
            p.u32(32768)
            p.u32(1)
            p.u32(0x12)
            ops = self.path_ops(path) + [(OP_READDIR, p.data())]
            u = self.compound(ops)
            for _ in range(len(ops) - 1):
                u.u32()
                u.u32()
            u.u32()
            u.u32()
            verf = u.fixed(8)
            while u.u32():
                cookie = u.u64()
                name = u.string()
                for _ in range(u.u32()):
                    u.u32()
                a = Unpacker(u.opaque())
                kind = a.u32()
                size = a.u64()
                names.append((name, kind, size))
            if u.u32():
                return names

    def read(self, path):
        data = b''
        while True:
            p = Packer()
            p.u32(0)
            p.fixed(b'\0' * 12)
            p.u64(len(data))
            p.u32(65536)
            ops = self.path_ops(path) + [(OP_READ, p.data())]
            u = self.compound(ops)
            for _ in range(len(ops) - 1):
                u.u32()
                u.u32()
            u.u32()
            u.u32()
            eof = u.u32()
            chunk = u.opaque()
            data += chunk
            if eof or not chunk:
                return data

def check4(address, minor, path, name):
    nfs = Nfs4(address, minor)
    if nfs.session:
        print(f'NFSv4.{minor}: session {nfs.session.hex()}, client {nfs.clientid:#x}')
    for entry, kind, size in nfs.readdir(path):
        print(f'{"dir " if kind == 2 else "file"} {size:10} {entry}')
    data = nfs.read(f'{path}/{name}')
    print(f'READ {name}: {len(data)} bytes: {data[:60]!r}')
    nfs.close()

# NLM 4 (the Open Group's XNFS), non-monitored locks, as PC-NFS's clients took

def nlm_lock_args(p, owner, fh, offset, length):
    p.string('dos64-host')
    p.opaque(fh)
    p.opaque(owner)
    p.i32(int.from_bytes(owner[:4], 'big') & 0x7fffffff)
    p.u64(offset)
    p.u64(length)

def checklock(address, nlm_port, export, name):
    nfs = Nfs3(address, export)
    fh = nfs.walk(name)
    nlm = RpcClient(f'{address.rsplit(":", 1)[0]}:{nlm_port}', NLM_PROG, 4)

    def call(proc, owner, exclusive, block=None, reclaim=False):
        p = Packer()
        p.opaque(b'cookie')
        if block is not None:
            p.u32(block)
        if proc != 4:
            p.u32(exclusive)
        nlm_lock_args(p, owner, fh, 0, 10)
        if proc == 22:
            p.u32(reclaim)
            p.i32(0)
        u = nlm.call(proc, p.data())
        u.opaque()
        return u.u32()

    results = {
        'NM_LOCK by owner A': call(22, b'ownerA', True, block=False),
        'TEST by owner B': call(1, b'ownerB', True),
        'NM_LOCK by owner B': call(22, b'ownerB', True, block=False),
        'UNLOCK by owner A': call(4, b'ownerA', True),
        'NM_LOCK by owner B again': call(22, b'ownerB', True, block=False),
        'UNLOCK by owner B': call(4, b'ownerB', True),
    }
    names = ['granted', 'denied', 'denied_nolocks', 'blocked', 'denied_grace_period', 'deadlck', 'rofs', 'stale_fh',
             'fbig', 'failed']
    for what, status in results.items():
        print(f'{what}: {names[status] if status < len(names) else status}')
    expected = [0, 1, 1, 0, 0, 0]
    return list(results.values()) == expected

def hostlock(address, nlm_port, export, name, start, length, lock):
    """An NM_LOCK, or an UNLOCK, of LENGTH bytes from START as the owner "host": its nlm4_stats."""
    nfs = Nfs3(address, export)
    fh = nfs.walk(name)
    nlm = RpcClient(f'{address.rsplit(":", 1)[0]}:{nlm_port}', NLM_PROG, 4)
    p = Packer()
    p.opaque(b'cookie')
    if lock:
        p.u32(False)
        p.u32(True)
    nlm_lock_args(p, b'host', fh, start, length)
    if lock:
        p.u32(False)
        p.i32(0)
    u = nlm.call(22 if lock else 4, p.data())
    u.opaque()
    status = u.u32()
    print(f'{"NM_LOCK" if lock else "UNLOCK"} {start} {length}: {"granted" if status == 0 else status}')
    return status

# The portmapper and rpcbind (RFC 1833), for TCP only

def serve_portmap(listen, address, mappings):
    host, port = listen.rsplit(':', 1)
    server = socket.create_server((host, int(port)), reuse_port=False)
    octets = address.split('.')

    def uaddr(port):
        return '.'.join(octets + [str(port >> 8), str(port & 255)])

    def reply(xid, body):
        p = Packer()
        p.u32(xid)
        p.u32(1)
        p.u32(0)
        p.u32(AUTH_NONE)
        p.opaque(b'')
        return p.data() + body

    def handle(conn):
        with conn:
            while (record := read_record(conn)) is not None:
                u = Unpacker(record)
                xid = u.u32()
                u.u32()
                u.u32()
                prog, vers, proc = u.u32(), u.u32(), u.u32()
                u.u32()
                u.opaque()
                u.u32()
                u.opaque()
                p = Packer()
                if prog != PMAP_PROG:
                    p.u32(1)
                elif vers not in (2, 3, 4):
                    p.u32(2)
                    p.u32(2)
                    p.u32(4)
                elif proc == 0:
                    p.u32(0)
                elif proc in (1, 2):
                    p.u32(0)
                    p.u32(0)
                elif proc == 3 and vers == 2:
                    q_prog, q_vers, q_prot = u.u32(), u.u32(), u.u32()
                    p.u32(0)
                    p.u32(mappings.get((q_prog, q_vers), 0) if q_prot == 6 else 0)
                elif proc == 3:
                    q_prog, q_vers = u.u32(), u.u32()
                    netid = u.string()
                    found = mappings.get((q_prog, q_vers)) if netid == 'tcp' else None
                    p.u32(0)
                    p.string(uaddr(found) if found else '')
                elif proc == 4:
                    p.u32(0)
                    for (m_prog, m_vers), m_port in sorted(mappings.items()):
                        p.u32(1)
                        p.u32(m_prog)
                        p.u32(m_vers)
                        if vers == 2:
                            p.u32(6)
                            p.u32(m_port)
                        else:
                            p.string('tcp')
                            p.string(uaddr(m_port))
                            p.string('nfs')
                    p.u32(0)
                else:
                    p.u32(3)
                send_record(conn, reply(xid, p.data()))

    print(f'portmap: on {listen}, answering at {address}', flush=True)
    while True:
        conn, _ = server.accept()
        threading.Thread(target=handle, args=(conn,), daemon=True).start()

def getport(address, prog, vers):
    pm = RpcClient(address, PMAP_PROG, 2)
    p = Packer()
    p.u32(prog)
    p.u32(vers)
    p.u32(6)
    p.u32(0)
    port = pm.call(3, p.data()).u32()
    p = Packer()
    p.u32(prog)
    p.u32(vers)
    p.string('tcp')
    p.string('')
    p.string('')
    uaddr = pm.call(3, p.data(), vers=4).string()
    pm.close()
    print(f'{prog} version {vers}: port {port}, rpcbind {uaddr or "none"}')
    return port

def main(argv):
    if len(argv) < 2:
        print(__doc__ or 'see the header of nfstool.py', file=sys.stderr)
        return 2
    command, args = argv[1], argv[2:]
    try:
        if command == 'portmap' and len(args) >= 3:
            mappings = {}
            for spec in args[2:]:
                prog, vers, port = (int(x) for x in spec.split(':'))
                mappings[(prog, vers)] = port
            serve_portmap(args[0], args[1], mappings)
        elif command == 'ping' and len(args) == 3:
            RpcClient(args[0], int(args[1]), int(args[2])).call(0)
        elif command == 'getport' and len(args) == 3:
            return 0 if getport(args[0], int(args[1]), int(args[2])) else 1
        elif command == 'push' and len(args) in (3, 4):
            nfs = Nfs3(args[0], args[1])
            push(nfs, nfs.root, args[2], '', read_owners(args[3] if len(args) == 4 else None))
        elif command == 'pull' and len(args) == 3:
            nfs = Nfs3(args[0], args[1])
            pull(nfs, nfs.root, args[2])
        elif command == 'check3' and len(args) == 3:
            check3(*args)
        elif command == 'check4' and len(args) == 4:
            check4(args[0], int(args[1]), args[2], args[3])
        elif command == 'checklock' and len(args) == 4:
            return 0 if checklock(*args) else 1
        elif command in ('lock', 'unlock') and len(args) == 6:
            return 1 if hostlock(*args[:4], int(args[4]), int(args[5]), command == 'lock') else 0
        else:
            print('nfstool.py: unknown command or wrong arguments; see the header of nfstool.py', file=sys.stderr)
            return 2
    except (OSError, RpcError, Nfs3Error) as e:
        print(f'nfstool.py {command}: {e}', file=sys.stderr)
        return 1
    return 0

if __name__ == '__main__':
    sys.exit(main(sys.argv))