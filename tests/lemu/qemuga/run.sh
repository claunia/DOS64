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
# The qemuga scenario: DOS64 with QEMUGA resident, driven from the host as libvirt drives QEMU's guest agent, through
# a virtio console port (VIOCON.SYS's QEMUGA$) and through a serial port (COM2), in LEMU's QEMU. See README.md.
#
# Usage: tests/lemu/qemuga/run.sh [virtio|serial|both]
#
# Environment:
#   LEMU_QEMU   LEMU's qemu-system-x86_64 (default: ~/Development/lemu/build-x86_64/qemu-system-x86_64)
#   PRESET      build preset whose images to use (default: uefi-debug)
#   OVMF_CODE, OVMF_VARS   the firmware (default: /usr/share/edk2/x64/OVMF_CODE.4m.fd and OVMF_VARS.4m.fd)
#   KVM         1 runs the VM with KVM (default: 1 when /dev/kvm can be opened)

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(git -C "$here" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
state="$root/build/$preset/lemu"
qemu="${LEMU_QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
ovmf_code="${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}"
ovmf_vars="${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}"
disk="$state/qemuga.img"
which="${1:-both}"

mkdir -p "$state"

# The disk: every package, VIOCON.SYS and the virtio network card's driver in CONFIG.SYS, QEMUGA in AUTOEXEC.BAT.
if [ ! -f "$disk" ]; then
    "$root/tests/lemu/vms/make-disk.sh" "$disk" > /dev/null
fi

printf 'DEVICE=C:\\DOS64\\VIOCON.SYS\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\nHOSTNAME=QGATEST\r\n' |
    mcopy -o -i "$disk@@1M" - ::/CONFIG.SYS

kvm=()
if [ "${KVM:-$([ -r /dev/kvm ] && [ -w /dev/kvm ] && echo 1 || echo 0)}" = 1 ]; then
    kvm=(-accel kvm -cpu host)
fi

failed=0

# Runs one transport: $1 is virtio or serial.
run() {
    local transport="$1" socket="$state/qemuga-$1.sock" vars="$state/qemuga-$1-vars.fd" line channel=()

    if [ "$transport" = virtio ]; then
        line='QEMUGA'
        channel=(-serial "file:$state/qemuga-$transport-com2.log"
            -chardev "socket,id=qga0,path=$socket,server=on,wait=off"
            -device virtio-serial-pci,id=vser0
            -device "virtserialport,bus=vser0.0,chardev=qga0,name=org.qemu.guest_agent.0")
    else
        line='QEMUGA /COM:2'
        channel=(-chardev "socket,id=qga0,path=$socket,server=on,wait=off" -serial chardev:qga0)
    fi

    printf '@ECHO OFF\r\n%s\r\n' "$line" | mcopy -o -i "$disk@@1M" - ::/AUTOEXEC.BAT
    mdel -i "$disk@@1M" ::/QGATEST.BIN 2> /dev/null || true
    cp "$ovmf_vars" "$vars"
    rm -f "$socket"

    echo "== qemuga-$transport: $line"
    "$qemu" -name "qemuga-$transport" -machine q35 -m 512 -display none "${kvm[@]}" \
        -drive "if=pflash,format=raw,readonly=on,file=$ovmf_code" -drive "if=pflash,format=raw,file=$vars" \
        -serial "file:$state/qemuga-$transport-serial.log" "${channel[@]}" \
        -device ahci,id=ahci -drive "if=none,id=disk0,format=raw,file=$disk" -device ide-hd,drive=disk0,bus=ahci.0 \
        -netdev user,id=net0 -device virtio-net-pci,netdev=net0,mac=52:54:00:12:34:56 &
    local pid=$!

    local result=0
    python3 -I "$here/qga.py" "$socket" --expect-host-name QGATEST --file-check "$state/qemuga-expected.bin" ||
        result=1

    # guest-shutdown switches the VM off: QEMU ends by itself.
    local waited=0
    while kill -0 "$pid" 2> /dev/null && [ $waited -lt 60 ]; do
        sleep 1
        waited=$((waited + 1))
    done

    if kill -0 "$pid" 2> /dev/null; then
        echo "FAIL guest-shutdown: the VM is still on after a minute"
        kill "$pid"
        result=1
    else
        echo "PASS guest-shutdown: the VM switched off"
    fi

    wait "$pid" 2> /dev/null || true

    # What the agent wrote is on the disk.
    if mcopy -o -i "$disk@@1M" ::/QGATEST.BIN "$state/qemuga-written.bin" 2> /dev/null &&
        cmp -s "$state/qemuga-written.bin" "$state/qemuga-expected.bin"; then
        echo "PASS the disk holds what guest-file-write wrote"
    else
        echo "FAIL the disk does not hold what guest-file-write wrote"
        result=1
    fi

    rm -f "$socket" "$state/qemuga-written.bin" "$state/qemuga-expected.bin"
    [ $result = 0 ] || failed=1
}

case "$which" in
    virtio | serial) run "$which" ;;
    both)
        run virtio
        run serial
        ;;
    *)
        sed -n '/^# Usage:/,/^# Environment:/p' "$0" | sed '$d; s/^# \{0,1\}//' >&2
        exit 2
        ;;
esac

if [ $failed = 0 ]; then echo "qemuga: passed"; else echo "qemuga: FAILED"; fi

exit $failed