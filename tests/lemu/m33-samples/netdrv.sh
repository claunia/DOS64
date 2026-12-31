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
# The check of the SDK's network samples (RESOLVE, PING, TCPECHO, UDPECHO, HTTPGET, CHAT, NETUSE, SNIFFER) and of its
# TSRs and drivers (TSRCLOCK, SNAP, SERVICE and CALLER, TIMER.SYS and TIMER, RAMDISK.SYS): each built in \DEV\SAMPLES
# with MAKE and with NINJA on DOS64, then run.
#
# Usage: tests/lemu/m33-samples/netdrv.sh
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh, with the self-hosted SDK in \DEV, on q35 with two
# network cards: a virtio-net on QEMU's user network, by DHCP, and an e1000 on a QEMU multicast socket, 192.168.77.10,
# whose other computer, 192.168.77.20, is netdrv-host.py. The host serves an echo on TCP and UDP, a page over HTTP, one
# over HTTPS with a certificate of a test CA (tests/lemu/m15-network/start-tls-server.sh), and a share with Samba
# (start-samba.sh), all on unprivileged ports of 127.0.0.1, without root. AUTOEXEC.BAT builds the samples, runs each
# with its output on COM1, and switches off; netdrv-host.py connects clients to the servers in the VM, plays BOB in
# the chat, sends the sniffer frames, and presses keys through QEMU's monitor. RESOLVE and HTTPGET also reach the
# Internet: dns.google and https://www.freedos.org/. Prints PASS or FAIL and returns 0 or 1. After a pass the
# scenario's files in build/<preset>/lemu are deleted, and the serial log, m33-netdrv.log, stays.
#
# Environment: PRESET (default uefi-debug); QEMU, LEMU's qemu-system-x86_64 (default
# ~/Development/lemu/build-x86_64/qemu-system-x86_64); ACCEL (default -accel kvm -cpu host, which clang needs to build
# the samples in a reasonable time; -accel tcg without KVM); DEV_DIR, a staged \DEV with clang, when the preset was
# built without the self-hosted LLVM (default: the preset's own stage); BASE_PORT, the first of the host's ports it
# uses (default 18300); TIMEOUT in seconds (default 7200); SKIP_BUILD=1 runs the samples as the image has them, built
# on the host, without building them on DOS64 or checking their builds.

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
here="$root/tests/lemu/m33-samples"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
accel="${ACCEL:--accel kvm -cpu host}"
state="$root/build/$preset/lemu"
dev="${DEV_DIR:-$root/build/$preset/stage/DEV}"
base="${BASE_PORT:-18300}"
http_port=$base echo_port=$((base + 1)) tcp_forward=$((base + 2)) udp_forward=$((base + 3)) tls_port=$((base + 4))
smb_port=$((base + 5)) mcast_port=$((base + 6))
name=m33-netdrv
boot="$state/$name.img"
vars="$state/$name-vars.fd"
log="$state/$name.log"
www="$state/$name-www"
results="$state/$name-host.txt"
monitor="$state/$name.monitor"
samba="$state/$name-samba"
tls="$state/$name-tls"
user="$(id -un)"

if [ ! -f "$dev/BIN/CLANG.EXE" ] && [ ! -f "$dev/BIN/clang.exe" ]; then
    echo "netdrv.sh: $dev has no clang: build the preset with the self-hosted LLVM, or set DEV_DIR" >&2
    exit 2
fi

mkdir -p "$state" "$www"
rm -f "$log" "$results" "$monitor"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
printf 'Hello from the host over HTTP\r\n' >"$www/hello.txt"

# The disk, with the SDK's \DEV and the samples' sources as they are in the tree.
PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" --size 2048 >/dev/null || exit 1
for item in "$dev"/*; do
    [ "$(basename "$item")" = SAMPLES ] && continue
    mcopy -s -o -i "$boot@@1M" "$item" ::/DEV/ || exit 1
done
mcopy -s -o -i "$boot@@1M" "$root"/sdk/samples/* ::/DEV/SAMPLES/ || exit 1

printf '%s\r\n' 'DEVICE=C:\DOS64\VIRTIO.SYS' 'DEVICE=C:\DOS64\E1000.SYS' 'IFS=C:\DOS64\SMB.IFS' \
    'DEVICE=C:\DEV\SAMPLES\RAMDISK\RAMDISK.SYS 4096' >"$state/$name-config.sys"
printf '%s\r\n' 'Protocol TCPIP' '    Bind VIRTIO' '    IP_Address DHCP' 'Protocol TCPIP' '    Bind E1000' \
    '    IP_Address 192.168.77.10' '    IP_Netmask 255.255.255.0' >"$state/$name-net.cfg"

# The programs, as MAKE and NINJA name them, a few to a line, and as DEL names them.
targets=("resolve/resolve.exe ping/ping.exe tcpecho/tcpecho.exe udpecho/udpecho.exe"
    "httpget/httpget.exe chat/chat.exe netuse/netuse.exe sniffer/sniffer.exe"
    "tsrclock/tsrclock.exe snap/snap.exe service/service.exe service/caller.exe"
    "chardev/timer.exe chardev/timer.sys ramdisk/ramdisk.sys")
build=()
for line in "${targets[@]}"; do
    build+=("DEL ${line//\//\\}" "MAKE $line >& AUX")
done
build+=('ECHO M33NET-MAKE-AGAIN > AUX')
for line in "${targets[@]}"; do build+=("MAKE $line >& AUX"); done
for line in "${targets[@]}"; do build+=("DEL ${line//\//\\}"); done
build+=('ECHO M33NET-NINJA > AUX')
for line in "${targets[@]}"; do build+=("NINJA $line >& AUX"); done
build+=('ECHO M33NET-NINJA-AGAIN > AUX')
for line in "${targets[@]}"; do build+=("NINJA $line >& AUX"); done
[ -n "${SKIP_BUILD:-}" ] && build=()

printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'ECHO M33NET-BEGIN > AUX' 'CALL C:\DEV\DEVVARS' 'CD \DEV\SAMPLES' \
    'ECHO M33NET-MAKE > AUX' "${build[@]}" 'ECHO M33NET-BUILT > AUX' 'IPCONFIG /RENEW > AUX' \
    'ECHO M33NET-RESOLVE > AUX' 'RESOLVE\RESOLVE dns.google 8.8.8.8 > AUX' \
    'ECHO M33NET-PING > AUX' 'PING\PING 10.0.2.2 3 > AUX' \
    'ECHO M33NET-TCPECHO > AUX' "TCPECHO\\TCPECHO 10.0.2.2 $echo_port TCP-from-DOS64 > AUX" \
    'TCPECHO\TCPECHO /S 7 > AUX' \
    'ECHO M33NET-UDPECHO > AUX' "UDPECHO\\UDPECHO 10.0.2.2 $echo_port UDP-from-DOS64 > AUX" \
    'UDPECHO\UDPECHO /S 7 > AUX' \
    'ECHO M33NET-HTTP > AUX' "HTTPGET\\HTTPGET http://10.0.2.2:$http_port/hello.txt > AUX" \
    'ECHO M33NET-HTTPS-LOCAL > AUX' "HTTPGET\\HTTPGET https://10.0.2.2:$tls_port/ > AUX" \
    'ECHO M33NET-HTTPS > AUX' 'HTTPGET\HTTPGET https://www.freedos.org/ C:\FREEDOS.HTM > AUX' \
    'ECHO M33NET-NETUSE > AUX' "NETUSE\\NETUSE \\\\10.0.2.100\\share $user Dos64Test! > AUX" \
    'ECHO M33NET-SNIFFER > AUX' 'SNIFFER\SNIFFER 1 /N:8 /T:30 > AUX' \
    'ECHO M33NET-CHAT > AUX' 'CHAT\CHAT ALICE /T:30 > AUX' \
    'ECHO M33NET-TSRCLOCK > AUX' 'TSRCLOCK\TSRCLOCK > AUX' 'SNAP\SNAP > AUX' 'ECHO M33NET-SNAP-KEY > AUX' \
    'DELAY 8' 'ECHO M33NET-SNAPPED > AUX' 'TYPE SNAP0001.TXT > AUX' 'ECHO M33NET-SNAP-END > AUX' \
    'SNAP\SNAP > AUX' 'TSRCLOCK\TSRCLOCK > AUX' \
    'ECHO M33NET-SERVICE > AUX' 'SERVICE\SERVICE > AUX' 'SERVICE\SERVICE > AUX' \
    'SERVICE\CALLER first note > AUX' 'SERVICE\CALLER second note > AUX' 'SERVICE\CALLER /U > AUX' \
    'SERVICE\CALLER > AUX' \
    'ECHO M33NET-TIMER > AUX' 'DEVLOAD CHARDEV\TIMER.SYS > AUX' 'CHARDEV\TIMER > AUX' 'TYPE TIMER$ > AUX' \
    'CHARDEV\TIMER 5000000 > AUX' 'CHARDEV\TIMER /STOP > AUX' 'CHARDEV\TIMER /START > AUX' \
    'ECHO M33NET-RAMDISK > AUX' 'COPY C:\DEV\SAMPLES\README.TXT D:\ > AUX' 'DIR D:\ > AUX' \
    'DEVLOAD RAMDISK\RAMDISK.SYS /X > AUX' 'DEVLOAD RAMDISK\RAMDISK.SYS 1024 > AUX' \
    'COPY C:\DEV\SAMPLES\README.TXT E:\ > AUX' 'DIR E:\ > AUX' \
    'ECHO M33NET-END > AUX' 'REBOOT /P' >"$state/$name-autoexec.bat"
mcopy -o -i "$boot@@1M" "$state/$name-config.sys" ::/CONFIG.SYS
mcopy -o -i "$boot@@1M" "$state/$name-autoexec.bat" ::/AUTOEXEC.BAT
mcopy -o -i "$boot@@1M" "$state/$name-net.cfg" ::/DOS64/NET.CFG

# The host's servers.
python3 -m http.server "$http_port" --bind 127.0.0.1 --directory "$www" >"$state/$name-http.log" 2>&1 &
http=$!
TLS_DIR="$tls" TLS_PORT="$tls_port" "$root/tests/lemu/m15-network/start-tls-server.sh" >/dev/null
# smbd is started in a session of its own: it is not run with a process group of its own, and the SIGTERM that ends
# it would end this script too.
SAMBA_DIR="$samba" SMB_PORT="$smb_port" setsid -w "$root/tests/lemu/m15-network/start-samba.sh" >/dev/null
python3 -I "$here/netdrv-host.py" "$log" "$monitor" "$results" "$echo_port" "$tcp_forward" "$udp_forward" \
    "$mcast_port" >"$state/$name-host.log" 2>&1 &
host=$!

stop() {
    kill "$http" "$host" 2>/dev/null
    pkill -f "s_server.*$tls" 2>/dev/null
    pkill -f "$samba" 2>/dev/null
}
trap stop EXIT

# The user network's forwards: the servers in the VM from the host's ports, and the guest's 10.0.2.100:445 to Samba.
forwards="hostfwd=tcp:127.0.0.1:$tcp_forward-:7,hostfwd=udp:127.0.0.1:$udp_forward-:7"
forwards+=",guestfwd=tcp:10.0.2.100:445-cmd:nc 127.0.0.1 $smb_port"

# shellcheck disable=SC2086
timeout "${TIMEOUT:-7200}" "$qemu" -name "$name" -machine q35 $accel -m 1024 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -monitor "unix:$monitor,server,nowait" \
    -netdev "user,id=net0,$forwards" \
    -device virtio-net-pci,netdev=net0 \
    -netdev "socket,id=net1,mcast=230.0.0.1:$mcast_port" -device e1000,netdev=net1,mac=52:54:00:12:34:77

sleep 2
stop
trap - EXIT

result=PASS

fail() {
    [ "$result" = PASS ] && result="FAIL ($1)"
    echo "  failed: $1"
}

# What lies between two markers of the log.
section() { sed -n "/$1/,/$2/p" "$log"; }
expect() { section "$1" "$2" | grep -a -- "$3" >/dev/null || fail "$4"; }

programs=(resolve ping tcpecho udpecho httpget chat netuse sniffer tsrclock snap service caller timer)
[ -n "${SKIP_BUILD:-}" ] && programs=()
for program in "${programs[@]}"; do
    section M33NET-MAKE M33NET-MAKE-AGAIN |
        grep -a "o [a-z]*/$program.exe" >/dev/null || fail "MAKE did not build $program"
done
if [ -z "${SKIP_BUILD:-}" ]; then
    expect M33NET-MAKE M33NET-MAKE-AGAIN "-o chardev/timer.sys" "MAKE did not link TIMER.SYS"
    expect M33NET-MAKE M33NET-MAKE-AGAIN "-o ramdisk/ramdisk.sys" "MAKE did not link RAMDISK.SYS"
    section M33NET-MAKE M33NET-MAKE-AGAIN | grep -ai "error" >/dev/null && fail "MAKE reported an error"
    [ "$(section M33NET-MAKE-AGAIN M33NET-NINJA | grep -ac "Nothing to be done\|is up to date")" -ge 15 ] ||
        fail "a second MAKE built again"
    [ "$(section 'M33NET-NINJA[^-]*$' M33NET-NINJA-AGAIN | grep -ac "LINK ")" -eq 15 ] ||
        fail "NINJA did not link all 15"
    section 'M33NET-NINJA[^-]*$' M33NET-NINJA-AGAIN | grep -a "FAILED" >/dev/null && fail "NINJA failed"
    [ "$(section M33NET-NINJA-AGAIN M33NET-BUILT | grep -ac "no work to do")" -eq 4 ] ||
        fail "a second NINJA built again"
fi

expect M33NET-RESOLVE M33NET-PING "Route 10.0.2.0/24 on eth0" "RESOLVE's routes"
expect M33NET-RESOLVE M33NET-PING "Route 0.0.0.0/0 through 10.0.2.2" "RESOLVE's default route"
expect M33NET-RESOLVE M33NET-PING "DNS server 10.0.2.3" "RESOLVE's DNS server"
expect M33NET-RESOLVE M33NET-PING "^dns.google:.*8\.8\.8\.8" "RESOLVE dns.google"
expect M33NET-RESOLVE M33NET-PING "8\.8\.8\.8 is dns.google" "RESOLVE 8.8.8.8 back to its name"
[ "$(section M33NET-PING M33NET-TCPECHO | grep -ac "Reply from 10.0.2.2")" -eq 3 ] || fail "PING's replies"
expect M33NET-PING M33NET-TCPECHO "received = 3, lost = 0" "PING's statistics"
expect M33NET-TCPECHO M33NET-UDPECHO "Received: TCP-from-DOS64" "TCPECHO's client"
expect M33NET-TCPECHO M33NET-UDPECHO "Client 3 left" "TCPECHO's server with three clients"
grep -q "TCP clients echoed 3 of 3" "$results" || fail "TCPECHO's server did not echo three clients"
[ "$(section M33NET-UDPECHO M33NET-HTTP | grep -ac "UDP-from-DOS64: answered")" -eq 4 ] || fail "UDPECHO's client"
grep -q "UDP clients echoed 3 of 3" "$results" || fail "UDPECHO's server did not echo three clients"
expect M33NET-HTTP M33NET-HTTPS-LOCAL "Hello from the host over HTTP" "HTTPGET over HTTP"
expect M33NET-HTTPS-LOCAL M33NET-HTTPS "Subject     CN=dos64test.local" "HTTPGET's refused certificate"
expect M33NET-HTTPS M33NET-NETUSE "bytes of body saved in C:" "HTTPGET over HTTPS"
expect M33NET-HTTPS M33NET-NETUSE "TLSv1" "HTTPGET's TLS version"
expect M33NET-NETUSE M33NET-SNIFFER "share is drive" "NETUSE's mapping"
expect M33NET-NETUSE M33NET-SNIFFER "Long file name.txt" "NETUSE's directory"
expect M33NET-NETUSE M33NET-SNIFFER "the text was the same" "NETUSE's file"
expect M33NET-NETUSE M33NET-SNIFFER "dropped" "NETUSE's drop"
expect M33NET-SNIFFER M33NET-CHAT "ARP who has 192.168.77.99? Tell 192.168.77.20" "SNIFFER's ARP"
expect M33NET-SNIFFER M33NET-CHAT "ICMP type 8 code 0, echo request" "SNIFFER's ICMP"
expect M33NET-SNIFFER M33NET-CHAT "TCP 40000 -> 80" "SNIFFER's TCP"
expect M33NET-SNIFFER M33NET-CHAT "UDP 5555 -> 6666, 8 bytes" "SNIFFER's UDP"
expect M33NET-CHAT M33NET-TSRCLOCK "BOB (192.168.77.20) is in the chat" "CHAT found BOB"
expect M33NET-CHAT M33NET-TSRCLOCK "<BOB> Hello from the host" "CHAT showed BOB's line"
expect M33NET-CHAT M33NET-TSRCLOCK "  BOB (192.168.77.20)" "CHAT's /WHO"
grep -q "Chat HELLO from ALICE" "$results" || fail "CHAT's broadcast did not come"
grep -q "Chat SAY ALICE: hi bob" "$results" || fail "CHAT's line did not come"
grep -q "Chat BYE ALICE" "$results" || fail "CHAT did not say goodbye"
expect M33NET-TSRCLOCK M33NET-SNAP-KEY "TSRCLOCK loaded" "TSRCLOCK did not load"
expect M33NET-TSRCLOCK M33NET-SNAP-KEY "SNAP loaded" "SNAP did not load"
section M33NET-SNAPPED M33NET-SNAP-END | head -3 | grep -aE "[0-2][0-9]:[0-5][0-9]:[0-5][0-9] *.?$" >/dev/null ||
    fail "SNAP's file has no TSRCLOCK clock"
expect M33NET-SNAP-END M33NET-SERVICE "SNAP unloaded" "SNAP did not unload"
expect M33NET-SNAP-END M33NET-SERVICE "TSRCLOCK unloaded" "TSRCLOCK did not unload"
expect M33NET-SERVICE M33NET-TIMER "The NOTES service is loaded" "SERVICE did not load"
expect M33NET-SERVICE M33NET-TIMER "already loaded" "SERVICE's second run"
expect M33NET-SERVICE M33NET-TIMER " 2. second note" "CALLER's notes"
expect M33NET-SERVICE M33NET-TIMER "SERVICE unloaded" "CALLER /U"
expect M33NET-SERVICE M33NET-TIMER "not loaded: run SERVICE" "SERVICE stayed loaded"
expect M33NET-TIMER M33NET-RAMDISK "TIMER.SYS: the TIMER\$ device" "TIMER.SYS did not load"
section M33NET-TIMER M33NET-RAMDISK |
    grep -aE "took 2[5-9][0-9]{4} microseconds by TIMER" >/dev/null || fail "TIMER's wait"
expect M33NET-TIMER M33NET-RAMDISK "TIMER\$ set to 5000000, now reads 5000" "TIMER's setting"
section M33NET-TIMER M33NET-RAMDISK |
    grep -aE "running; its counter runs at [1-9][0-9]* MHz, a count every" >/dev/null ||
    fail "TIMER's status"
expect M33NET-TIMER M33NET-RAMDISK " ns; 1 reader" "TIMER's readers"
section M33NET-TIMER M33NET-RAMDISK |
    grep -aE "Stopped for 100 ms, TIMER.* went from ([0-9]+) to \1 microseconds" >/dev/null ||
    fail "TIMER's stop"
expect M33NET-TIMER M33NET-RAMDISK "microseconds, stopped;" "TIMER /STOP"
grep -aq "RAMDISK.SYS: drive D:, 4096 KB of memory, FAT16" "$log" || fail "RAMDISK.SYS from CONFIG.SYS"
expect M33NET-RAMDISK M33NET-END "Volume in drive D is RAMDISK" "the RAM disk D:"
expect M33NET-RAMDISK M33NET-END "Unknown or incorrect parameter in command line" "RAMDISK.SYS took a wrong switch"
expect M33NET-RAMDISK M33NET-END "RAMDISK.SYS: drive E:, 1024 KB of memory, FAT12" "DEVLOAD RAMDISK.SYS"
expect M33NET-RAMDISK M33NET-END "Volume in drive E is RAMDISK" "the RAM disk E:"
[ "$(section M33NET-RAMDISK M33NET-END | grep -aic "README.TXT")" -ge 2 ] || fail "files on the RAM disks"
grep -aq M33NET-END "$log" || fail "the batch did not end"

echo "$result"
[ "$result" = PASS ] || exit 1

PRESET="$preset" "$root/tests/lemu/vms/clean.sh" "$name.img" "$name-vars.fd" "$name-www" "$name-config.sys" \
    "$name-autoexec.bat" "$name-net.cfg" "$name-http.log" "$name-host.txt" "$name-host.log" "$name-samba" \
    "$name-tls" "$name.monitor"