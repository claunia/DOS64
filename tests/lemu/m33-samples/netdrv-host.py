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
# The host's side of netdrv.sh, the check of the network and TSR samples: it serves TCP and UDP echo for the samples'
# clients, connects several clients at once to their servers in the VM, plays a second computer in the chat and sends
# the sniffer frames to decode on the VM's second network, a QEMU multicast socket, and presses the keys the samples
# wait for through QEMU's monitor. It follows the VM's COM1 log, whose markers say what runs, and writes what it saw
# to its result file, one line each, for netdrv.sh to check.
#
# Usage: netdrv-host.py <serial log> <monitor socket> <result file> <echo port> <TCP forward> <UDP forward>
#                       <multicast port>

import socket
import struct
import sys
import threading
import time

log_path, monitor_path, result_path = sys.argv[1:4]
echo_port, tcp_forward, udp_forward, mcast_port = (int(a) for a in sys.argv[4:8])

GROUP = '230.0.0.1'
HOST_MAC = bytes.fromhex('525400aabb20')  # The second computer's, on the multicast network.
HOST_IP = socket.inet_aton('192.168.77.20')
VM_IP = socket.inet_aton('192.168.77.10')
BROADCAST_IP = socket.inet_aton('192.168.77.255')
results = open(result_path, 'a', buffering=1)
lock = threading.Lock()

def result(text):
    with lock:
        results.write(text + '\n')

# QEMU's monitor, through which keys are pressed in the VM.

def keys(names):
    with socket.socket(socket.AF_UNIX) as m:
        m.connect(monitor_path)
        m.settimeout(1)
        for name in names:
            m.sendall(('sendkey %s\n' % name).encode())
            time.sleep(0.15)
        time.sleep(0.5)

def type_text(text):
    names = {' ': 'spc', '\n': 'ret', '/': 'slash'}
    keys([names.get(c, c) for c in text])

# Echo servers for TCPECHO's and UDPECHO's clients.

def tcp_echo_server():
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(('127.0.0.1', echo_port))
    s.listen(8)
    while True:
        c, _ = s.accept()
        threading.Thread(target=lambda c=c: [c.sendall(d) for d in iter(lambda: c.recv(1024), b'')],
                         daemon=True).start()

def udp_echo_server():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(('127.0.0.1', echo_port))
    while True:
        data, peer = s.recvfrom(2048)
        s.sendto(data, peer)

# Several clients at once for the servers in the VM, reached through QEMU's forwards.

def tcp_clients():
    sockets = []
    for i in range(3):
        c = socket.create_connection(('127.0.0.1', tcp_forward), timeout=20)
        sockets.append(c)
    # All three are connected before any sends, so the server serves them at once.
    good = 0
    for i, c in enumerate(sockets):
        c.sendall(b'client %d' % i)
    for i, c in enumerate(sockets):
        data = b''
        while len(data) < len(b'client %d' % i):
            data += c.recv(64)
        good += data == b'client %d' % i
    for c in sockets:
        c.close()
    result('TCP clients echoed %d of 3' % good)

def udp_clients():
    good = 0
    sockets = [socket.socket(socket.AF_INET, socket.SOCK_DGRAM) for _ in range(3)]
    for i, c in enumerate(sockets):
        c.settimeout(5)
        c.sendto(b'datagram %d' % i, ('127.0.0.1', udp_forward))
    for i, c in enumerate(sockets):
        try:
            good += c.recvfrom(64)[0] == b'datagram %d' % i
        except socket.timeout:
            pass
    result('UDP clients echoed %d of 3' % good)

# The multicast network: raw Ethernet frames, as QEMU's socket netdev carries them in UDP datagrams.

def checksum(data):
    if len(data) % 2:
        data += b'\0'
    total = sum(struct.unpack('!%dH' % (len(data) // 2), data))
    while total >> 16:
        total = (total & 0xFFFF) + (total >> 16)
    return ~total & 0xFFFF

def ipv4(protocol, source, destination, payload):
    header = struct.pack('!BBHHHBBH4s4s', 0x45, 0, 20 + len(payload), 0x1234, 0, 64, protocol, 0, source, destination)
    header = header[:10] + struct.pack('!H', checksum(header)) + header[12:]
    return header + payload

def udp(source_port, destination_port, data):
    return struct.pack('!HHHH', source_port, destination_port, 8 + len(data), 0) + data

def ethernet(destination, kind, payload):
    frame = destination + HOST_MAC + struct.pack('!H', kind) + payload
    return frame + b'\0' * max(0, 60 - len(frame))

mcast = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
mcast.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
mcast.bind(('', mcast_port))
mcast.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton(GROUP) + socket.inet_aton('0.0.0.0'))
mcast.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, 1)

def send_frame(frame):
    mcast.sendto(frame, (GROUP, mcast_port))

def chat_send(mac, text):
    send_frame(ethernet(mac, 0x0800, ipv4(17, HOST_IP, VM_IP, udp(5160, 5160, text.encode()))))

vm_mac = None
chat_greeted = threading.Event()

def multicast_peer():
    """Answers ARP for the second computer, and plays BOB in the chat."""
    global vm_mac
    while True:
        frame, _ = mcast.recvfrom(2048)
        if len(frame) < 14 or frame[6:12] == HOST_MAC:
            continue
        kind = struct.unpack('!H', frame[12:14])[0]
        if kind == 0x0806 and len(frame) >= 42 and frame[38:42] == HOST_IP and frame[20:22] == b'\0\1':
            arp = struct.pack('!HHBBH6s4s6s4s', 1, 0x0800, 6, 4, 2, HOST_MAC, HOST_IP, frame[22:28], frame[28:32])
            send_frame(ethernet(frame[6:12], 0x0806, arp))
            result('ARP answered for 192.168.77.20')
        elif kind == 0x0800 and len(frame) >= 42 and frame[23] == 17:
            header = (frame[14] & 15) * 4
            ports = struct.unpack('!HH', frame[14 + header:18 + header])
            data = frame[22 + header:14 + struct.unpack('!H', frame[16:18])[0]].decode(errors='replace')
            if ports[1] != 5160:
                continue
            if data.startswith('CHAT1 HELLO ') and not chat_greeted.is_set():
                vm_mac = frame[6:12]
                result('Chat HELLO from %s' % data[12:])
                chat_send(vm_mac, 'CHAT1 HERE BOB')
                time.sleep(1)
                chat_send(vm_mac, 'CHAT1 SAY BOB\tHello from the host')
                chat_greeted.set()
            elif data.startswith('CHAT1 SAY '):
                result('Chat SAY %s' % data[10:].replace('\t', ': '))
            elif data.startswith('CHAT1 BYE '):
                result('Chat BYE %s' % data[10:])

def sniffer_frames():
    """Broadcast frames of each kind for SNIFFER to decode: ARP, ICMP, TCP and UDP."""
    everyone = b'\xff' * 6
    arp = struct.pack('!HHBBH6s4s6s4s', 1, 0x0800, 6, 4, 1, HOST_MAC, HOST_IP, b'\0' * 6,
                      socket.inet_aton('192.168.77.99'))
    icmp = struct.pack('!BBHHH', 8, 0, 0, 0x4242, 1) + b'ping'
    icmp = icmp[:2] + struct.pack('!H', checksum(icmp)) + icmp[4:]
    tcp = struct.pack('!HHIIBBHHH', 40000, 80, 1000, 0, 5 << 4, 0x02, 8192, 0, 0)
    frames = [ethernet(everyone, 0x0806, arp), ethernet(everyone, 0x0800, ipv4(1, HOST_IP, BROADCAST_IP, icmp)),
              ethernet(everyone, 0x0800, ipv4(6, HOST_IP, BROADCAST_IP, tcp)),
              ethernet(everyone, 0x0800, ipv4(17, HOST_IP, BROADCAST_IP, udp(5555, 6666, b'sniff me')))]
    for _ in range(10):
        for frame in frames:
            send_frame(frame)
            time.sleep(0.25)

def follow():
    """Reads the serial log as it grows, and acts on the markers."""
    done = set()
    position = 0
    text = ''
    while True:
        try:
            with open(log_path, 'rb') as f:
                f.seek(position)
                chunk = f.read()
        except FileNotFoundError:
            chunk = b''
        position += len(chunk)
        text += chunk.decode(errors='replace')

        def once(marker, action):
            if marker in text and marker not in done:
                done.add(marker)
                threading.Thread(target=action, daemon=True).start()

        def tcp_serve():
            time.sleep(2)
            try:
                tcp_clients()
            except OSError as e:
                result('TCP clients failed: %s' % e)
            time.sleep(2)
            keys(['ret'])

        def udp_serve():
            time.sleep(2)
            udp_clients()
            time.sleep(2)
            keys(['ret'])

        def chat():
            chat_greeted.wait(60)
            time.sleep(3)
            type_text('hi bob\n')
            time.sleep(3)
            type_text('/who\n')

        once('Echoing on TCP port 7', tcp_serve)
        once('Echoing on UDP port 7', udp_serve)
        once('Listening on eth1', sniffer_frames)
        once('In the chat as ALICE', chat)
        once('M33NET-SNAP-KEY', lambda: (time.sleep(2), keys(['shift-f12'])))
        if 'M33NET-END' in text:
            return
        time.sleep(0.5)

threading.Thread(target=tcp_echo_server, daemon=True).start()
threading.Thread(target=udp_echo_server, daemon=True).start()
threading.Thread(target=multicast_peer, daemon=True).start()
follow()
time.sleep(1)