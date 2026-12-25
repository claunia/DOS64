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
# M27's USB Attached SCSI test, run without a person: FAT and exFAT volumes on a UAS disk on USB 3 (xHCI, with
# streams) and on one on USB 2 (EHCI, without), read, written, compared and checked, the USB 3 disk unplugged and
# plugged in again, and the time a large file takes against a Bulk-Only flash drive on USB 3.
#
# Usage: tests/lemu/m27-usb/uas.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh from AHCI with the disks of make-disks.sh (fresh copies: D: and
# E: on USB 3, G: and H: on USB 2) and a Bulk-Only disk of 256 MiB on a second xHCI controller (F:), and an AUTOEXEC.BAT
# that writes what it does to COM1 and switches off. For each drive: TYPE HELLO.TXT, COPY of a 32 MB file of random
# bytes to it and back to NUL, each timed, FC /B against the original, DIR and CHKDSK. The USB 3 disk is then taken away
# and given back through QEMU's monitor (a usb-uas added later is attached by its "attached" property), and its files
# compared again.
# Prints the log between UAS-BEGIN and UAS-END, then a line for each check, and exits with the number that failed.
# Its files are in build/<preset>/lemu/m27-uas: once every check has passed, only serial.log stays there.
#
# Environment:
#   PRESET  build preset whose images to use (default: uefi-debug)
#   QEMU    the QEMU to run (default: qemu-system-x86_64; LEMU's works too)
#   ACCEL   its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-qemu-system-x86_64}"
accel="${ACCEL:--accel kvm -cpu host}"
state="$root/build/$preset/lemu"
work="$state/m27-uas"
vars="$work/vars.fd"
log="$work/serial.log"
monitor="$(mktemp -u "${TMPDIR:-/tmp}/m27-uas-XXXXXX.sock")"  # A socket's path is short.

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
"$root/tests/lemu/m27-usb/make-disks.sh" "$work" || exit 1
truncate -s 256M "$work/bot.img"
echo 'start=2048, type=c' | sfdisk -q "$work/bot.img"
mformat -i "$work/bot.img@@1M" -F -T 522240 -h 16 -s 63 -v BOT ::

boot="$work/boot.img"
batch="$work/autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
head -c 33554432 /dev/urandom >"$work/big.bin"
mcopy -o -i "$boot@@1M" "$work/big.bin" ::/BIG.BIN

{
    printf '%s\r\n' 'PATH C:\DOS64' 'ECHO UAS-BEGIN > AUX'

    for drive in D E F G H; do
        printf '%s\r\n' "ECHO == $drive: > AUX" "TYPE $drive:\\HELLO.TXT > AUX" 'TIMER ON > NUL' \
            "COPY C:\\BIG.BIN $drive:\\ > AUX" 'TIMER > AUX' 'TIMER ON > NUL' "COPY $drive:\\BIG.BIN NUL > NUL" \
            'TIMER > AUX' "FC /B C:\\BIG.BIN $drive:\\BIG.BIN > AUX" "DIR $drive: > AUX" "CHKDSK $drive: > AUX"
    done

    printf '%s\r\n' 'ECHO UAS-UNPLUG > AUX' 'DELAY 5' 'ECHO UAS-REPLUG > AUX' 'DELAY 10' 'VER > NUL' \
        'ECHO == again > AUX' \
        'TYPE D:\HELLO.TXT > AUX' 'FC /B C:\BIG.BIN D:\BIG.BIN > AUX' 'FC /B C:\BIG.BIN E:\BIG.BIN > AUX' \
        'CHKDSK E: > AUX' 'ECHO UAS-END > AUX' 'REBOOT /P'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

# Waits for a line of the log, at most a few minutes.
wait_for()
{
    for _ in $(seq 600); do
        grep -aq "$1" "$log" 2>/dev/null && return 0
        sleep 0.5
    done

    return 1
}

hmp() { printf '%s\n' "$1" | socat - "UNIX-CONNECT:$monitor" >/dev/null; }

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-900}" "$qemu" -name dos64-m27-uas -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null \
    -monitor "unix:$monitor,server=on,wait=off" -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -device qemu-xhci,id=xhci -device usb-uas,bus=xhci.0,id=uas3 \
    -drive "if=none,id=u3a,format=raw,file=$work/uas3-fat.img" -device scsi-hd,bus=uas3.0,lun=0,drive=u3a \
    -drive "if=none,id=u3b,format=raw,file=$work/uas3-exfat.img" -device scsi-hd,bus=uas3.0,lun=1,drive=u3b \
    -device usb-ehci,id=ehci -device usb-uas,bus=ehci.0,id=uas2 \
    -drive "if=none,id=u2a,format=raw,file=$work/uas2-fat.img" -device scsi-hd,bus=uas2.0,lun=0,drive=u2a \
    -drive "if=none,id=u2b,format=raw,file=$work/uas2-exfat.img" -device scsi-hd,bus=uas2.0,lun=1,drive=u2b \
    -device qemu-xhci,id=xhci2 -drive "if=none,id=bot,format=raw,file=$work/bot.img" \
    -device usb-storage,bus=xhci2.0,drive=bot "$@" &
vm=$!

# The USB 3 disk goes and comes back, its units on new drives of the same files.
if wait_for UAS-UNPLUG; then
    hmp 'device_del uas3'
    wait_for UAS-REPLUG
    hmp "drive_add 0 if=none,id=u3c,format=raw,file=$work/uas3-fat.img"
    hmp "drive_add 0 if=none,id=u3d,format=raw,file=$work/uas3-exfat.img"
    hmp 'device_add usb-uas,bus=xhci.0,id=uas3b'
    hmp 'device_add scsi-hd,bus=uas3b.0,lun=0,drive=u3c'
    hmp 'device_add scsi-hd,bus=uas3b.0,lun=1,drive=u3d'
    hmp 'qom-set /machine/peripheral/uas3b attached true'
fi

wait "$vm"
rm -f "$monitor"

out="$(tr -d '\r' <"$log")"
sed -n '/UAS-BEGIN/,/UAS-END/p' <<<"$out"

failed=0

# A check passes when <pattern> is found at least <count> times.
check()
{
    local found

    found="$(grep -Ec "$3" <<<"$out")"

    if [ "$found" -ge "$2" ]; then
        echo "PASS: $1"
    else
        echo "FAIL: $1 ($found of $2)"
        failed=$((failed + 1))
    fi
}

check 'UAS on USB 3, with streams, at start and once plugged in again' 2 'xhci0:[0-9.]+: USB Attached SCSI, streams'
check 'UAS on USB 2, without streams' 1 'ehci0:[0-9.]+: USB Attached SCSI$'
check 'TYPE read HELLO.TXT on the FAT drives, and again after the plug' 3 '^Hello from UAS'
check 'FC found no differences, on each drive and after the plug' 7 'no differences encountered'
check 'the USB 3 disk went away' 2 'usb[0-9]+: removed'
check 'the end was reached' 1 'UAS-END'

if grep -q 'timed out' <<<"$out"; then
    echo 'FAIL: a command timed out'
    failed=$((failed + 1))
fi

# Once every check has passed, the disks go and the log stays (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m27-uas

exit "$failed"