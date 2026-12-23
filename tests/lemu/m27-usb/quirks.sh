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
#
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# M27's test of a user's own USB mass storage quirks, run without a person: LOADER.INI's usb-storage.quirks= gives
# QEMU's usb-uas (46f4:0003) NO_UAS and NO_REPORT_LUNS in place of its own, and its usb-storage (46f4:0001) quirks
# besides its own, by Linux's letters and DOS64's names, beside a device written wrongly; the log tells of each, and
# the disks are read and written with them.
#
# Usage: tests/lemu/m27-usb/quirks.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh from AHCI, with \EFI\DOS64\LOADER.INI holding the setting, a
# usb-uas disk on qemu-xhci with the two units of make-disks.sh's USB 3 disk, and a Bulk-Only disk of 64 MiB on a
# second xHCI controller. Its AUTOEXEC.BAT writes what it does to COM1 and switches off: TYPE of the UAS disk's
# HELLO.TXT, which only its unit 0 has, COPY of a 4 MB file to the Bulk-Only disk and FC /B against the original, and
# CHKDSK. Prints the log between QUIRKS-BEGIN and QUIRKS-END with the kernel's USB lines, then a line for each check,
# and exits with the number that failed.
# Its files are in build/<preset>/lemu/m27-quirks: once every check has passed, only serial.log stays there.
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
work="$state/m27-quirks"
vars="$work/vars.fd"
log="$work/serial.log"

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
"$root/tests/lemu/m27-usb/make-disks.sh" "$work" || exit 1
truncate -s 64M "$work/bot.img"
echo 'start=2048, type=6' | sfdisk -q "$work/bot.img"
mformat -i "$work/bot.img@@1M" -T 129024 -h 16 -s 63 -v BOT ::

boot="$work/boot.img"
batch="$work/autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
head -c 4194304 /dev/urandom >"$work/big.bin"
mcopy -o -i "$boot@@1M" "$work/big.bin" ::/BIG.BIN

# The usb-uas disk: NO_UAS and NO_REPORT_LUNS in place of its own, by Linux's letters. The usb-storage disk:
# SINGLE_LUN, SLOW, NO_MODE_SENSE, FIRST_READ and SYNC_WRITES besides its own, by names and letters. A device
# written wrongly, left out.
printf '%s\r\n' '; M27: a user'"'"'s own USB mass storage quirks' \
    'usb-storage.quirks=46f4:0003:uj, 46f4:0001:+SLOW+w+sny, 46g4:1:s' >"$work/loader.ini"
mmd -D s -i "$boot@@1M" ::/EFI ::/EFI/DOS64 2>/dev/null
mcopy -o -i "$boot@@1M" "$work/loader.ini" ::/EFI/DOS64/LOADER.INI

{
    printf '%s\r\n' 'PATH C:\DOS64' 'ECHO QUIRKS-BEGIN > AUX' 'TYPE D:\HELLO.TXT > AUX' 'COPY C:\BIG.BIN E:\ > AUX' \
        'FC /B C:\BIG.BIN E:\BIG.BIN > AUX' 'CHKDSK E: > AUX' 'ECHO QUIRKS-END > AUX' 'REBOOT /P'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-600}" "$qemu" -name dos64-m27-quirks -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -device qemu-xhci,id=xhci -device usb-uas,bus=xhci.0,id=uas3 \
    -drive "if=none,id=u3a,format=raw,file=$work/uas3-fat.img" -device scsi-hd,bus=uas3.0,lun=0,drive=u3a \
    -drive "if=none,id=u3b,format=raw,file=$work/uas3-exfat.img" -device scsi-hd,bus=uas3.0,lun=1,drive=u3b \
    -device qemu-xhci,id=xhci2 -drive "if=none,id=bot,format=raw,file=$work/bot.img" \
    -device usb-storage,bus=xhci2.0,drive=bot "$@"

out="$(tr -d '\r' <"$log")"
grep -E 'LOADER.INI|quirks|UAS|usb\]? ?usb[0-9]+:' <<<"$out" | grep -v '^ECHO'
sed -n '/QUIRKS-BEGIN/,/QUIRKS-END/p' <<<"$out"

failed=0

# A check passes when <pattern> is found exactly <count> times.
check()
{
    local found

    found="$(grep -Ec "$3" <<<"$out")"

    if [ "$found" -eq "$2" ]; then
        echo "PASS: $1"
    else
        echo "FAIL: $1 ($found, not $2)"
        failed=$((failed + 1))
    fi
}

check 'LOADER.INI gives the usb-uas disk its quirks' 1 'LOADER.INI gives 46f4:0003 its quirks: NO_UAS, NO_REPORT_LUNS$'
check 'LOADER.INI gives the usb-storage disk quirks besides its own' 1 \
    'LOADER.INI gives 46f4:0001 these quirks besides its own: SINGLE_LUN, SLOW, NO_MODE_SENSE, FIRST_READ, SYNC_WRITES$'
check 'the device written wrongly is left out' 1 \
    "usb-storage.quirks=: the vendor and product are 4 hexadecimal digits each: 46g4:1:s, left out"
check 'UAS is used though LOADER.INI says it does not work: usb-uas has no Bulk-Only' 1 \
    'xhci0:1: 46f4:0003 UAS used though LOADER.INI says it does not work: the device has no Bulk-Only'
check 'the usb-uas disk is driven with the quirks' 1 \
    'xhci0:1: 46f4:0003 quirks, as LOADER.INI says: NO_UAS, NO_REPORT_LUNS$'
check 'the usb-storage disk is driven with the quirks' 1 \
    'xhci1:1: 46f4:0001 quirks, as LOADER.INI says: SINGLE_LUN, SLOW, NO_MODE_SENSE, FIRST_READ, SYNC_WRITES$'
check 'no REPORT LUNS: the usb-uas disk has its unit 0 alone, beside the Bulk-Only disk' 2 \
    'usb[0-9]+: QEMU +QEMU HARDDISK.* MiB in 512 byte sectors'
check 'TYPE read HELLO.TXT on the UAS disk' 1 '^Hello from UAS3FAT'
check 'FC found no differences on the Bulk-Only disk' 1 'no differences encountered'
check 'the end was reached' 1 'QUIRKS-END'

# Once every check has passed, the disks go and the log stays (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m27-quirks

exit "$failed"