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
# The check that the PCI network drivers whose cards interrupt on their INTx line keep working with it: each takes its
# card's interrupt, quiets the level-triggered line in its handler and loses no event.
#
# Usage: tests/lemu/m32-nicirq/nic.sh <bcm5701|bcm5704|tulip|tulip-21041|via-rhine|3c905c|pcnet|i82557b|i82559er|
#                                      e1000|e1000e>
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh on q35 with LEMU's card of that name on QEMU's user
# network, its driver loaded by CONFIG.SYS. A Python HTTP server on the host's 127.0.0.1 serves a random file of
# MEGABYTES (default 4) megabytes. AUTOEXEC.BAT waits for DHCP, PINGs the host, fetches the file with WGET, hashes it
# with SHA256DEEP, waits a minute doing nothing, PINGs again and switches off, its output sent to COM1. The host
# checks that the card took INTx, the replies, the hash, and that the batch came to its end. Prints PASS or FAIL and
# returns 0 or 1. After a pass its disk in build/<preset>/lemu is deleted and the serial log, m32-nicirq-<card>.log,
# stays.
#
# Environment: PRESET (default uefi-debug); QEMU, LEMU's qemu-system-x86_64 (default
# ~/Development/lemu/build-x86_64/qemu-system-x86_64); ACCEL (default -accel tcg, as KVM fails while VMware's vmmon
# is loaded; -accel kvm -cpu host otherwise); PORT, the HTTP server's (default 18080); MEGABYTES; TIMEOUT in seconds
# (default 1800); DRIVER, a driver file to put on the disk instead of the build's, such as one built from an older
# commit, to compare; SWITCHES, put after the driver on its DEVICE= line, as /NOMSI for TG3.SYS, which the log must
# then show kept off MSI; NAME, the VM's and its files' name (default m32-nicirq-<card>).

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
accel="${ACCEL:--accel tcg}"
port="${PORT:-18080}"
megabytes="${MEGABYTES:-4}"
state="$root/build/$preset/lemu"
card="${1:-}"

case "$card" in
    bcm5701 | bcm5704) driver=TG3 ;;
    tulip | tulip-21041) driver=TULIP ;;
    via-rhine) driver=RHINE ;;
    3c905c) driver=3C905 ;;
    pcnet) driver=PCNET ;;
    i82557b | i82559er) driver=EEPRO100 ;;
    e1000) driver=E1000 ;;
    e1000e) driver=E1000E ;;
    *)
        sed -n '20,41p' "$0"
        exit 2
        ;;
esac

name="${NAME:-m32-nicirq-$card}"
switches="${SWITCHES:-}"
boot="$state/$name.img"
vars="$state/$name-vars.fd"
log="$state/$name.log"
www="$state/$name-www"

mkdir -p "$state" "$www"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
head -c $((megabytes * 1048576 + 4321)) /dev/urandom >"$www/BIG.BIN"
hash="$(sha256sum "$www/BIG.BIN" | cut -d' ' -f1)"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
printf '%s\r\n' "DEVICE=C:\\DOS64\\$driver.SYS${switches:+ $switches}" >"$state/$name-config.sys"
printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'ECHO NICIRQ-BEGIN > AUX' 'IPCONFIG /RENEW > AUX' 'IPCONFIG > AUX' \
    'PING -n 4 10.0.2.2 > AUX' "WGET -nv -O C:\\BIG.BIN http://10.0.2.2:$port/BIG.BIN >& AUX" \
    'SHA256DEEP C:\BIG.BIN > AUX' 'ECHO NICIRQ-IDLE > AUX' 'DELAY 60' 'PING -n 4 10.0.2.2 > AUX' \
    'ECHO NICIRQ-END > AUX' 'REBOOT /P' >"$state/$name-autoexec.bat"
mcopy -o -i "$boot@@1M" "$state/$name-config.sys" ::/CONFIG.SYS
mcopy -o -i "$boot@@1M" "$state/$name-autoexec.bat" ::/AUTOEXEC.BAT
[ -n "${DRIVER:-}" ] && mcopy -o -i "$boot@@1M" "$DRIVER" "::/DOS64/$driver.SYS"

python3 -m http.server "$port" --bind 127.0.0.1 --directory "$www" >"$state/$name-http.log" 2>&1 &
server=$!
trap 'kill "$server" 2>/dev/null' EXIT
rm -f "$log"

# shellcheck disable=SC2086
timeout "${TIMEOUT:-1800}" "$qemu" -name "dos64-$name" -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -netdev user,id=net0 -device "$card,netdev=net0"

kill "$server" 2>/dev/null
wait "$server" 2>/dev/null
trap - EXIT

result=PASS

fail() { [ "$result" = PASS ] && result="FAIL ($1)"; }

grep -aq "interrupts by INTx" "$log" || fail "no INTx"
case "$switches" in
    *[Nn][Oo][Mm][Ss][Ii]*) grep -aq "MSI and MSI-X left off, as its driver asked" "$log" || fail "not kept off MSI" ;;
esac
[ "$(sed -n '/NICIRQ-BEGIN/,/NICIRQ-IDLE/p' "$log" | grep -ac 'Reply from 10.0.2.2')" -eq 4 ] ||
    fail "PING before the download"
grep -aiq "$hash" "$log" || fail "the file's hash"
[ "$(sed -n '/NICIRQ-IDLE/,/NICIRQ-END/p' "$log" | grep -ac 'Reply from 10.0.2.2')" -eq 4 ] ||
    fail "PING after a minute idle"
grep -aq NICIRQ-END "$log" || fail "the batch did not end"
echo "$result $card"
[ "$result" = PASS ] || exit 1

PRESET="$preset" "$root/tests/lemu/vms/clean.sh" "$name.img" "$name-vars.fd" "$name-www" "$name-config.sys" \
    "$name-autoexec.bat" "$name-http.log"