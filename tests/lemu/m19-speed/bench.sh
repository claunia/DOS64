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
# M19's speed measures: SYSINFO's disk benchmark on a disk of each controller, and the time COPY and clang take.
#
# Usage: tests/lemu/m19-speed/bench.sh [extra QEMU arguments...]
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh from AHCI with sparse disks of 8 GiB on AHCI, NVMe and
# USB 3 (xHCI) and of 256 MiB on USB 2 (EHCI) and full speed USB (OHCI and UHCI), and an AUTOEXEC.BAT that copies a file
# of 64 MB to NUL, starts clang twice and writes SYSINFO's report, with their times on COM1, then switches off. The
# lines of the report with the speeds are printed. The host reads a sparse file at gigabytes a second, so what is
# measured is DOS64's path. Once the report is printed, its disks in build/<preset>/lemu are deleted, and m19-serial.log
# stays.
#
# Environment:
#   PRESET  build preset whose images to use (default: uefi-debug)
#   QEMU    the QEMU to run (default: qemu-system-x86_64)
#   ACCEL   its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" for LEMU's QEMU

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
boot="$state/m19-boot.img"
batch="$state/m19-autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
head -c 67108864 /dev/urandom >"$state/m19-big.bin"
mcopy -o -i "$boot@@1M" "$state/m19-big.bin" ::/BIG.BIN
printf '%s\r\n' 'PATH C:\DOS64;C:\DEV\BIN' 'ECHO M19-BEGIN > AUX' 'ECHO COPY BIG.BIN NUL > AUX' 'TIMER ON > NUL' \
    'COPY C:\BIG.BIN NUL' 'TIMER > AUX' 'ECHO CLANG --version, twice > AUX' 'TIMER ON > NUL' 'CLANG --version > NUL' \
    'TIMER > AUX' 'TIMER ON > NUL' 'CLANG --version > NUL' 'TIMER > AUX' 'SYSINFO /R:C:\S.TXT' \
    'FIND "/s" C:\S.TXT > AUX' 'FIND "second" C:\S.TXT > AUX' 'ECHO M19-END > AUX' 'REBOOT /P' >"$batch"
mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

for disk in ahci nvme xhci; do [ -f "$state/m19-$disk.img" ] || truncate -s 8G "$state/m19-$disk.img"; done
for disk in ehci ohci uhci; do [ -f "$state/m19-$disk.img" ] || truncate -s 256M "$state/m19-$disk.img"; done

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-600}" "$qemu" -name dos64-m19 -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -drive "if=none,id=d1,format=raw,file=$state/m19-ahci.img" -device ide-hd,drive=d1,bus=ahci.1 \
    -drive "if=none,id=d2,format=raw,file=$state/m19-nvme.img" -device nvme,drive=d2,serial=M19 \
    -device qemu-xhci,id=xhci -drive "if=none,id=d3,format=raw,file=$state/m19-xhci.img" \
    -device usb-storage,bus=xhci.0,drive=d3 \
    -device usb-ehci,id=ehci -drive "if=none,id=d4,format=raw,file=$state/m19-ehci.img" \
    -device usb-storage,bus=ehci.0,drive=d4 \
    -device pci-ohci,id=ohci -drive "if=none,id=d5,format=raw,file=$state/m19-ohci.img" \
    -device usb-storage,bus=ohci.0,drive=d5 \
    -device piix3-usb-uhci,id=uhci -drive "if=none,id=d6,format=raw,file=$state/m19-uhci.img" \
    -device usb-storage,bus=uhci.0,drive=d6 "$@"

sed -n '/M19-BEGIN/,/M19-END/p' "$log" | tr -d '\r' |
    grep -i 'COPY BIG\|CLANG --\|Elapsed\|Sequential\|Random\|Access time\|Cached read\|file write'
grep -q M19-END "$log" || exit 1

# The run is over: the disks go and the log stays (see tests/lemu/vms/clean.sh).
PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m19-boot.img m19-big.bin m19-autoexec.bat m19-ahci.img m19-nvme.img \
    m19-xhci.img m19-ehci.img m19-ohci.img m19-uhci.img