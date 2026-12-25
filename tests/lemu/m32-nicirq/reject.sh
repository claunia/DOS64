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
# The check that a driver of the Linux driver interface refuses a switch it does not take: /NOMSI, TG3.SYS's own, given
# to E1000.SYS, and a switch TG3.SYS does not know.
#
# Usage: tests/lemu/m32-nicirq/reject.sh
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh on q35 with an e1000 and a bcm5701 card, CONFIG.SYS
# loading E1000.SYS /NOMSI and TG3.SYS /FAST. Each driver must say the switch is unknown and not load: no card takes
# its interrupt, and IPCONFIG finds no interface. Prints PASS or FAIL and returns 0 or 1; after a pass its disk in
# build/<preset>/lemu is deleted and the serial log, m32-nicirq-reject.log, stays.
#
# Environment: PRESET (default uefi-debug); QEMU, LEMU's qemu-system-x86_64 (default
# ~/Development/lemu/build-x86_64/qemu-system-x86_64); ACCEL (default -accel tcg); TIMEOUT in seconds (default 600);
# NAME, the VM's and its files' name (default m32-nicirq-reject).

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
accel="${ACCEL:--accel tcg}"
state="$root/build/$preset/lemu"
name="${NAME:-m32-nicirq-reject}"
boot="$state/$name.img"
vars="$state/$name-vars.fd"
log="$state/$name.log"

mkdir -p "$state"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
printf '%s\r\n' 'DEVICE=C:\DOS64\E1000.SYS /NOMSI' 'DEVICE=C:\DOS64\TG3.SYS /FAST' >"$state/$name-config.sys"
printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'ECHO REJECT-BEGIN > AUX' 'IPCONFIG > AUX' 'ECHO REJECT-END > AUX' \
    'REBOOT /P' >"$state/$name-autoexec.bat"
mcopy -o -i "$boot@@1M" "$state/$name-config.sys" ::/CONFIG.SYS
mcopy -o -i "$boot@@1M" "$state/$name-autoexec.bat" ::/AUTOEXEC.BAT
rm -f "$log"

# shellcheck disable=SC2086
timeout "${TIMEOUT:-600}" "$qemu" -name "dos64-$name" -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -netdev user,id=net0 -device e1000,netdev=net0 -netdev user,id=net1 -device bcm5701,netdev=net1

result=PASS

fail() { [ "$result" = PASS ] && result="FAIL ($1)"; }

grep -aq "E1000.SYS: unknown switch /NOMSI; use /Q" "$log" || fail "E1000.SYS took /NOMSI"
grep -aq "TG3.SYS: unknown switch /FAST; use /NOMSI and /Q" "$log" || fail "TG3.SYS took /FAST"
grep -aq "interrupts by" "$log" && fail "a card was taken"
grep -aq REJECT-END "$log" || fail "the batch did not end"
echo "$result reject"
[ "$result" = PASS ] || exit 1

PRESET="$preset" "$root/tests/lemu/vms/clean.sh" "$name.img" "$name-vars.fd" "$name-config.sys" "$name-autoexec.bat"