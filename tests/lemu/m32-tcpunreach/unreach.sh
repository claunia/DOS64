#!/usr/bin/env bash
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
# How DOS64's TCP/IP stack takes ICMP's errors: a connection refused by a reset, and connections, a lookup and a ping
# that a router answers with "network unreachable", as VirtualBox's NAT does when it cannot reach the host.
#
# Usage: tests/lemu/m32-tcpunreach/unreach.sh [extra QEMU arguments...]
#
# QEMU runs in a network namespace of its own (unshare -rn, no root needed) that has only its loopback, so that QEMU's
# user network reaches the host's 127.0.0.1 through 10.0.2.2, where a Python HTTP server answers on port 8088 and
# nothing on 8099 (a reset), and nothing else: a connection to any other address fails on the host with "network is
# unreachable", which QEMU's slirp tells the guest with ICMP's network unreachable, and so do the DNS servers of the
# host's resolv.conf. A FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh boots an AUTOEXEC.BAT that runs WGET,
# FTP and PING with TIMER, their output on COM1, then switches off. The lines between the markers are printed, and
# checked. Once the run has passed, its disks in build/<preset>/lemu are deleted, and m32-tcpunreach-serial.log stays.
#
# Environment:
#   PRESET  build preset whose images to use (default: uefi-debug)
#   QEMU    the QEMU to run (default: LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL   its accelerator's arguments (default: -accel tcg)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel tcg}"
state="$root/build/$preset/lemu"
vars="$state/m32-tcpunreach-vars.fd"
log="$state/m32-tcpunreach-serial.log"
boot="$state/m32-tcpunreach.img"
batch="$state/m32-tcpunreach-autoexec.bat"
script="$state/m32-tcpunreach-ftp.txt"
www="$state/m32-tcpunreach-www"

mkdir -p "$state" "$www"
[ -f "$vars" ] || cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
echo "It works." >"$www/index.html"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
printf '%s\r\n' 'quit' >"$script"
mcopy -o -i "$boot@@1M" "$script" ::/FTP.TXT
printf '%s\r\n' 'PATH C:\DOS64;C:\APPS\BIN' 'DEVLOAD C:\DOS64\VIRTIO.SYS > NUL' 'IPCONFIG /RENEW > NUL' \
    'ECHO TCPU-BEGIN > AUX' \
    'ECHO [WGET, served] > AUX' 'TIMER ON > NUL' 'WGET -t 1 -o C:\W0.LOG -O NUL http://10.0.2.2:8088/' \
    'ECHO exit %? > AUX' 'TIMER > AUX' 'TYPE C:\W0.LOG > AUX' \
    'ECHO [WGET, refused] > AUX' 'TIMER ON > NUL' 'WGET -t 1 -o C:\W1.LOG -O NUL http://10.0.2.2:8099/' \
    'ECHO exit %? > AUX' 'TIMER > AUX' 'TYPE C:\W1.LOG > AUX' \
    'ECHO [WGET, unreachable] > AUX' 'TIMER ON > NUL' 'WGET -t 1 -o C:\W2.LOG -O NUL http://192.0.2.1/' \
    'ECHO exit %? > AUX' 'TIMER > AUX' 'TYPE C:\W2.LOG > AUX' \
    'ECHO [FTP, refused] > AUX' 'TIMER ON > NUL' 'FTP -s:C:\FTP.TXT 10.0.2.2 8099 > AUX' 'TIMER > AUX' \
    'ECHO [FTP, unreachable] > AUX' 'TIMER ON > NUL' 'FTP -s:C:\FTP.TXT 192.0.2.1 > AUX' 'TIMER > AUX' \
    'ECHO [PING, unreachable] > AUX' 'PING -n 1 192.0.2.1 > AUX' \
    'ECHO [WGET, a name with no DNS server to reach] > AUX' 'TIMER ON > NUL' \
    'WGET -t 1 -o C:\W3.LOG -O NUL http://unreach.example/' 'ECHO exit %? > AUX' 'TIMER > AUX' \
    'TYPE C:\W3.LOG > AUX' 'ECHO TCPU-END > AUX' 'REBOOT /P' >"$batch"
mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

rm -f "$log"
# shellcheck disable=SC2086,SC2016
timeout "${TIMEOUT:-900}" unshare -rn sh -c '
    ip link set lo up
    python3 -m http.server 8088 --bind 127.0.0.1 --directory "$1" >/dev/null 2>&1 &
    server=$!
    shift
    "$@"
    kill $server' sh "$www" "$qemu" -name m32-tcpunreach -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -netdev user,id=net0 -device virtio-net-pci,netdev=net0 "$@"

result="$(sed -n '/TCPU-BEGIN/,/TCPU-END/p' "$log" | tr -d '\r')"
echo "$result"

failed=0
check()
{
    if ! grep -q -- "$1" <<<"$result"; then
        echo "FAIL: $2" >&2
        failed=1
    fi
}

check 'TCPU-END' 'the run did not end'
check '200 OK' 'WGET did not fetch from the server on the host'
check 'Connection refused' 'WGET was not refused by the closed port'
check 'No route to host' 'WGET did not say the address cannot be reached'
check '> ftp: connect :Connection refused' 'FTP was not refused by the closed port'
if grep -q 'Connected to' <<<"$result"; then
    echo 'FAIL: FTP said it connected when it did not' >&2
    failed=1
fi
check '> ftp: connect :No route to host' 'FTP did not say the address cannot be reached'
check 'unreach.example' 'WGET did not try the name'
[ "$failed" = 0 ] || exit 1
echo passed

# The run is over: the disks go and the log stays (see tests/lemu/vms/clean.sh).
PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m32-tcpunreach.img m32-tcpunreach-autoexec.bat m32-tcpunreach-ftp.txt \
    m32-tcpunreach-www