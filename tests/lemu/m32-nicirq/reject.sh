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
# The check that a driver refuses a command line it does not take with one message, "Unknown or incorrect parameter
# in command line", said by the kernel or DEVLOAD and by nothing else: /NOMSI, TG3.SYS's own, given to E1000.SYS, a
# switch TG3.SYS does not know, a size too small for RAMDRIVE.SYS, a parameter of an IFS= line, a switch of a Wi-Fi
# driver, and DEVLOAD of a driver with a switch it does not take.
#
# Usage: tests/lemu/m32-nicirq/reject.sh
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh on q35 with an e1000 and a bcm5701 card, CONFIG.SYS
# loading E1000.SYS /NOMSI, TG3.SYS /FAST, RAMDRIVE.SYS 8, IFS=UDF.IFS /BOGUS and IWX.SYS /BOGUS, then AUTOEXEC.BAT
# running DEVLOAD HDA.SYS /BOGUS and DEVLOAD RAMDRIVE.SYS /Z. Each line must give the one message, and neither "Bad or
# missing", "Error in CONFIG.SYS" nor a driver's own words; no card takes its interrupt, and no RAM disk is made.
# Prints PASS or FAIL and returns 0 or 1; after a pass its disk in build/<preset>/lemu is deleted and the serial log,
# m32-nicirq-reject.log, stays.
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
printf '%s\r\n' 'DEVICE=C:\DOS64\E1000.SYS /NOMSI' 'DEVICE=C:\DOS64\TG3.SYS /FAST' 'DEVICE=C:\DOS64\RAMDRIVE.SYS 8' \
    'IFS=C:\DOS64\UDF.IFS /BOGUS' 'DEVICE=C:\DOS64\IWX.SYS /BOGUS' >"$state/$name-config.sys"
printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'ECHO REJECT-BEGIN > AUX' 'IPCONFIG > AUX' \
    'DEVLOAD C:\DOS64\HDA.SYS /BOGUS > AUX' 'IF ERRORLEVEL 1 ECHO DEVLOAD-HDA 1 > AUX' \
    'DEVLOAD C:\DOS64\RAMDRIVE.SYS /Z > AUX' 'IF ERRORLEVEL 1 ECHO DEVLOAD-RAMDRIVE 1 > AUX' 'ECHO REJECT-END > AUX' \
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

message="Unknown or incorrect parameter in command line"

# Five CONFIG.SYS lines and two DEVLOADs, each saying the message once.
[ "$(grep -ac "$message" "$log")" = 7 ] || fail "$(grep -ac "$message" "$log") messages, not 7"

for line in 1 2 3 4 5; do
    grep -aq "CONFIG.SYS line $line: unknown or incorrect parameter in command line" "$log" || fail "line $line"
    grep -aq "$message, CONFIG.SYS line $line" "$log" || fail "line $line not shown"
done

grep -aq "UDF.IFS: FS_INIT failed (87)" "$log" || fail "UDF.IFS took /BOGUS"
grep -aq "DEVLOAD-HDA 1" "$log" || fail "DEVLOAD HDA.SYS /BOGUS did not fail"
grep -aq "DEVLOAD-RAMDRIVE 1" "$log" || fail "DEVLOAD RAMDRIVE.SYS /Z did not fail"
grep -aqi "Bad or missing\|Error in CONFIG.SYS" "$log" && fail "another message was shown"
grep -aqi "unknown switch\|invalid switch\|invalid parameter\|unknown parameter\|disk size is" "$log" &&
    fail "a driver spoke of its command line"
grep -aq "RAM disk" "$log" && fail "a RAM disk was made"
grep -aq "interrupts by" "$log" && fail "a card was taken"
grep -aq REJECT-END "$log" || fail "the batch did not end"
echo "$result reject"
[ "$result" = PASS ] || exit 1

PRESET="$preset" "$root/tests/lemu/vms/clean.sh" "$name.img" "$name-vars.fd" "$name-config.sys" "$name-autoexec.bat"