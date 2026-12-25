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
# The check of character devices' IOCTL, open and close functions (driver ABI 20).
#
# Usage: tests/lemu/m33-chrioctl/ioctl.sh
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh on q35, CONFIG.SYS loading C:\TESTS\CHRIOCTL.SYS, whose
# IOCTL$ device has the new functions and whose OLDABI$ is added as a driver built before them adds it, and the SDK's
# SAMPLE.SYS, which adds its device with dos64k_add_char_device(). AUTOEXEC.BAT runs C:\TESTS\CHRTEST.EXE, which checks
# both devices through DOS64_SYS_IOCTL, opens and closes, and TYPE SAMPLE$; and the CHARDEV sample's TIMER.SYS, loaded
# too, is read, set, stopped and started by its TIMER.EXE through its IOCTLs. Prints PASS or FAIL and returns 0 or 1;
# after a pass its disk in build/<preset>/lemu is deleted and the serial log, m33-chrioctl.log, stays.
#
# Environment: PRESET (default uefi-debug); QEMU, LEMU's qemu-system-x86_64 (default
# ~/Development/lemu/build-x86_64/qemu-system-x86_64); ACCEL (default -accel tcg); TIMEOUT in seconds (default 600);
# NAME, the VM's and its files' name (default m33-chrioctl).

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
accel="${ACCEL:--accel tcg}"
state="$root/build/$preset/lemu"
name="${NAME:-m33-chrioctl}"
boot="$state/$name.img"
vars="$state/$name-vars.fd"
log="$state/$name.log"

mkdir -p "$state"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
printf '%s\r\n' 'DEVICE=C:\TESTS\CHRIOCTL.SYS' 'DEVICE=C:\DEV\SAMPLES\DRIVER\SAMPLE.SYS' \
    'DEVICE=C:\DEV\SAMPLES\CHARDEV\TIMER.SYS' >"$state/$name-config.sys"
printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'ECHO CHRIOCTL-BEGIN > AUX' 'C:\TESTS\CHRTEST.EXE' \
    'TYPE SAMPLE$ > AUX' 'ECHO CHRIOCTL-TIMER > AUX' 'C:\DEV\SAMPLES\CHARDEV\TIMER > AUX' \
    'C:\DEV\SAMPLES\CHARDEV\TIMER 5000000 > AUX' 'C:\DEV\SAMPLES\CHARDEV\TIMER /STOP > AUX' \
    'C:\DEV\SAMPLES\CHARDEV\TIMER /START > AUX' 'TYPE TIMER$ > AUX' 'ECHO CHRIOCTL-END > AUX' 'REBOOT /P' \
    >"$state/$name-autoexec.bat"
mcopy -o -i "$boot@@1M" "$state/$name-config.sys" ::/CONFIG.SYS
mcopy -o -i "$boot@@1M" "$state/$name-autoexec.bat" ::/AUTOEXEC.BAT
rm -f "$log"

# shellcheck disable=SC2086
timeout "${TIMEOUT:-600}" "$qemu" -name "dos64-$name" -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0

result=PASS

fail() { [ "$result" = PASS ] && result="FAIL ($1)"; }

grep -aqF 'CHRIOCTL.SYS: IOCTL$ added, checks 7' "$log" || fail "CHRIOCTL.SYS did not add its devices as it should"
grep -aqF 'character device OLDABI$' "$log" || fail "OLDABI\$ was not added"
grep -aq "CHRTEST.EXE: all passed" "$log" ||
    fail "$(grep -ao 'CHRTEST.EXE: failed 0x[0-9a-f]*' "$log" || echo 'CHRTEST.EXE did not run')"
grep -aq "Hello from SAMPLE.SYS" "$log" || fail "SAMPLE.SYS's device did not read"
timer="$(sed -n '/CHRIOCTL-TIMER/,/CHRIOCTL-END/p' "$log")"
grep -aqE "running; its counter runs at [1-9][0-9]* MHz, a count every [0-9]+ ns; 1 reader" <<<"$timer" ||
    fail "TIMER's status"
grep -aqE "took 2[5-9][0-9]{4} microseconds by TIMER" <<<"$timer" || fail "TIMER's wait"
grep -aqE "Stopped for 100 ms, TIMER.* went from ([0-9]+) to \1 microseconds" <<<"$timer" || fail "TIMER's stop"
grep -aq "TIMER\$ set to 5000000, now reads 5000" <<<"$timer" || fail "TIMER's setting"
grep -aq "microseconds, stopped;" <<<"$timer" || fail "TIMER /STOP"
grep -aq "TIMER\$ stopped at" <<<"$timer" || fail "TIMER /STOP's line"
grep -aq "TIMER\$ started at" <<<"$timer" || fail "TIMER /START's line"
grep -aq CHRIOCTL-END "$log" || fail "the batch did not end"
echo "$result chrioctl"
[ "$result" = PASS ] || exit 1

PRESET="$preset" "$root/tests/lemu/vms/clean.sh" "$name.img" "$name-vars.fd" "$name-config.sys" "$name-autoexec.bat"