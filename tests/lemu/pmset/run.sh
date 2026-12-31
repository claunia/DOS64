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
# The pmset scenario: DOS64's power timers (D406) in LEMU's QEMU. With POWERSAVE=DISK:1,MONITOR:1 in CONFIG.SYS, the
# SATA disk is sent STANDBY IMMEDIATE and the USB disk START STOP UNIT (seen in QEMU's traces of the IDE and SCSI
# commands), and the screen goes black, after a minute;
# a key shows it again and is not typed; PMSET shows the times, refuses a sleep time, sets new ones and writes them to
# CONFIG.SYS; and with /OFF:1 the computer switches itself off a minute later. See README.md.
#
# Usage: tests/lemu/pmset/run.sh
#
# Environment:
#   LEMU_QEMU   LEMU's qemu-system-x86_64 (default: ~/Development/lemu/build-x86_64/qemu-system-x86_64)
#   PRESET      build preset whose images to use (default: uefi-debug)
#   OVMF_CODE, OVMF_VARS   the firmware (default: /usr/share/edk2/x64/OVMF_CODE.4m.fd and OVMF_VARS.4m.fd)
#   KVM         1 runs the VM with KVM (default: 1 when /dev/kvm can be opened and VMware's vmmon is not loaded)

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(git -C "$here" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
state="$root/build/$preset/lemu"
qemu="${LEMU_QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
ovmf_code="${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}"
ovmf_vars="${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}"
disk="$state/pmset.img"
usb="$state/pmset-usb.img"
vars="$state/pmset-vars.fd"
monitor="$state/pmset-monitor.sock"
serial="$state/pmset-serial.log"
trace="$state/pmset-trace.log"

mkdir -p "$state"

# The disk: every package, the power timers in CONFIG.SYS, and nothing in AUTOEXEC.BAT but the prompt.
rm -f "$disk"
"$root/tests/lemu/vms/make-disk.sh" "$disk" > /dev/null
printf 'FILES=40\r\nPOWERSAVE=DISK:1,MONITOR:1\r\n' | mcopy -o -i "$disk@@1M" - ::/CONFIG.SYS
printf '@ECHO OFF\r\n' | mcopy -o -i "$disk@@1M" - ::/AUTOEXEC.BAT

# A USB disk beside it, with a FAT volume of its own.
rm -f "$usb"
mkfs.fat -C -n USBDISK "$usb" 16384 > /dev/null

kvm=()
kvm_default=0
if [ -r /dev/kvm ] && [ -w /dev/kvm ] && ! grep -q '^vmmon ' /proc/modules; then kvm_default=1; fi
if [ "${KVM:-$kvm_default}" = 1 ]; then kvm=(-accel kvm -cpu host); fi

cp "$ovmf_vars" "$vars"
rm -f "$monitor" "$serial" "$trace"
printf 'ide_bus_exec_cmd\nscsi_req_parsed\n' > "$state/pmset-events"

"$qemu" -name m33-pmset -machine q35 -m 512 -display none "${kvm[@]}" \
    -drive "if=pflash,format=raw,readonly=on,file=$ovmf_code" -drive "if=pflash,format=raw,file=$vars" \
    -serial "file:$serial" -monitor "unix:$monitor,server=on,wait=off" \
    -trace "events=$state/pmset-events,file=$trace" \
    -device ahci,id=ahci -drive "if=none,id=disk0,format=raw,file=$disk" -device ide-hd,drive=disk0,bus=ahci.0 \
    -device qemu-xhci,id=xhci -drive "if=none,id=usb0,format=raw,file=$usb" -device usb-storage,bus=xhci.0,drive=usb0 &
pid=$!

result=0
python3 -I "$here/drive.py" --monitor "$monitor" --serial "$serial" --trace "$trace" --state "$state" || result=1

# PMSET /OFF:1 switches the VM off a minute after the last use: QEMU ends by itself.
waited=0
while kill -0 "$pid" 2> /dev/null && [ $waited -lt 180 ]; do
    sleep 1
    waited=$((waited + 1))
done

if kill -0 "$pid" 2> /dev/null; then
    echo "FAIL switching off: the VM is still on three minutes after PMSET /OFF:1"
    kill "$pid"
    result=1
elif grep -q 'switching off after 60 seconds without use' "$serial"; then
    echo "PASS switching off: the VM switched itself off after a minute unused"
else
    echo "FAIL switching off: the VM stopped without the power timers' switching off"
    result=1
fi

wait "$pid" 2> /dev/null || true

# What PMSET wrote and showed is on the disk.
check() {
    local file="$1" what="$2" text="$3"

    if mtype -i "$disk@@1M" "::/$file" 2> /dev/null | tr -d '\r' | grep -F -- "$text" >/dev/null; then
        echo "PASS $what"
    else
        echo "FAIL $what: $file has no \"$text\""
        mtype -i "$disk@@1M" "::/$file" 2> /dev/null | sed 's/^/    /' || true
        result=1
    fi
}

check SHOW.TXT "PMSET shows the disks' time" "Disks stop after:    1 minute"
check SHOW.TXT "PMSET shows the monitor's time" "Monitor off after:   1 minute"
check SHOW.TXT "PMSET shows that the computer cannot sleep" "Sleep after:         never (this computer cannot sleep)"
check SLEEP.TXT "PMSET refuses a sleep time" "This computer cannot sleep."
check SET.TXT "PMSET shows the new times" "Switch off after:    1 minute"
check CONFIG.SYS "PMSET wrote the POWERSAVE line" "POWERSAVE=DISK:2,MONITOR:3,OFF:1"
check WOKE.TXT "the key that showed the screen was not typed" "WOKE"

if [ "$(mtype -i "$disk@@1M" ::/CONFIG.SYS | grep -ci powersave)" = 1 ]; then
    echo "PASS CONFIG.SYS has one POWERSAVE line"
else
    echo "FAIL CONFIG.SYS has more or fewer than one POWERSAVE line"
    result=1
fi

rm -f "$monitor"

# After a pass the disks go; after a failure they stay, to be examined.
if [ $result = 0 ]; then
    "$root/tests/lemu/vms/clean.sh" pmset.img pmset-usb.img pmset-vars.fd pmset-screen.ppm pmset-events > /dev/null
    echo "pmset: passed"
else
    echo "pmset: FAILED"
fi

exit $result