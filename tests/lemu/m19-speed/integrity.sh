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
#
# M19's check that large transfers keep files whole, on a disk of one controller with one file system.
#
# Usage: tests/lemu/m19-speed/integrity.sh <ahci|nvme|xhci|ehci|ohci|uhci> <fat32|exfat> <megabytes>
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh from AHCI with a test disk on the controller, D:,
# formatted on the host. AUTOEXEC.BAT copies a random file of that many megabytes from C: to D:, on D: again and back to
# C:, compares it there with FC, and switches off. The host then compares what came back with the file it made and
# checks the test disk with fsck.fat or fsck.exfat. Prints PASS or FAIL and returns 0 or 1. Full speed controllers move
# 1 MB/s: give them 2. After a pass, its disks in build/<preset>/lemu are deleted, and m19-serial.log stays; after a
# failure, they stay to be examined.
#
# Environment: PRESET, QEMU and ACCEL, as for bench.sh.

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-qemu-system-x86_64}"
accel="${ACCEL:--accel kvm -cpu host}"
state="$root/build/$preset/lemu"
vars="$state/m19-vars.fd"
log="$state/m19-serial.log"

mkdir -p "$state"
[ -f "$vars" ] || cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
bus="${1:-}"
fs="${2:-}"
megabytes="${3:-}"

if [ -z "$megabytes" ]; then
    sed -n '20,33p' "$0"
    exit 2
fi

boot="$state/m19-boot.img"
disk="$state/m19-test.img"
big="$state/m19-big.bin"
batch="$state/m19-autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
head -c $((megabytes * 1048576 + 12345)) /dev/urandom >"$big"
mcopy -o -i "$boot@@1M" "$big" ::/BIG.BIN
printf '%s\r\n' 'PATH C:\DOS64' 'ECHO M19-BEGIN > AUX' 'COPY C:\BIG.BIN D:\BIG.BIN' 'COPY D:\BIG.BIN D:\BIG2.BIN' \
    'COPY D:\BIG2.BIN C:\BACK.BIN' 'FC /B C:\BIG.BIN C:\BACK.BIN > AUX' 'ECHO M19-END > AUX' 'REBOOT /P' >"$batch"
mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

# The test disk: one partition from 1 MiB, with the file system made in a file of its own and put there.
rm -f "$disk" "$disk.part"
truncate -s 512M "$disk"
truncate -s 511M "$disk.part"

if [ "$fs" = exfat ]; then
    echo 'start=2048, type=7' | sfdisk -q "$disk"
    mkfs.exfat -q "$disk.part" >/dev/null
else
    echo 'start=2048, type=c' | sfdisk -q "$disk"
    mkfs.fat -F 32 "$disk.part" >/dev/null
fi

dd if="$disk.part" of="$disk" bs=1M seek=1 conv=notrunc status=none

case "$bus" in
    ahci) device=(-device ide-hd,drive=test,bus=ahci.1) ;;
    nvme) device=(-device "nvme,drive=test,serial=M19${NVME_MDTS:+,mdts=$NVME_MDTS}") ;;
    xhci) device=(-device qemu-xhci,id=usb -device "usb-storage,bus=usb.0,drive=test${USB_REMOVABLE:+,removable=on}") ;;
    ehci) device=(-device usb-ehci,id=usb -device usb-storage,bus=usb.0,drive=test) ;;
    ohci) device=(-device pci-ohci,id=usb -device usb-storage,bus=usb.0,drive=test) ;;
    uhci) device=(-device piix3-usb-uhci,id=usb -device usb-storage,bus=usb.0,drive=test) ;;
    *)
        echo "integrity.sh: unknown controller $bus" >&2
        exit 2
        ;;
esac

rm -f "$log" "$state/m19-back.bin"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-900}" "$qemu" -name dos64-m19 -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -drive "if=none,id=test,format=raw,file=$disk" "${device[@]}"

result=PASS
grep -q 'FC: no differences encountered' "$log" || result="FAIL (FC in DOS64)"
mcopy -o -i "$boot@@1M" ::/BACK.BIN "$state/m19-back.bin" 2>/dev/null
cmp -s "$big" "$state/m19-back.bin" || result="FAIL (the file that came back differs)"
dd if="$disk" of="$disk.part" bs=1M skip=1 status=none

if [ "$fs" = exfat ]; then
    fsck.exfat -n "$disk.part" >/dev/null 2>&1 || result="FAIL (fsck.exfat)"
else
    fsck.fat -n "$disk.part" >/dev/null 2>&1 || result="FAIL (fsck.fat)"
fi

rm -f "$disk.part"
echo "$result $bus $fs ${megabytes} MB"
[ "$result" = PASS ] || exit 1

# The disks go and the log stays (see tests/lemu/vms/clean.sh).
PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m19-boot.img m19-test.img m19-big.bin m19-back.bin m19-autoexec.bat