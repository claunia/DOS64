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
# UHCI in VMware: DOS64 in a VMware Workstation or Player virtual machine of its own with VMware's USB 1.1 controller
# and its USB 2.0 one, VMware's USB mouse and keyboard on them. Makes the machine in a scratch directory (a FAT disk of
# DOS64 from make-disk.sh, as a VMDK, whose AUTOEXEC.BAT powers off; UEFI firmware; COM1 to a file), runs it without a
# window, waits for it to switch itself off, then checks the kernel log: the UHCI controller starts, and the mouse,
# VMware's hub and the keyboard behind it are enumerated on it. VMware's kernel module, vmmon, must be loaded.
#
# Usage: tests/lemu/m11-hardware/uhci-vmware.sh [scratch directory]   (default: build/<preset>/vmware/uhci-vmware)
#
# Environment:
#   PRESET   build preset whose packages to use (default: uefi-debug)
#   VMRUN_T  vmrun's host type: ws or player (default: ws)
#   KEEP     1 keeps the machine; by default it is deleted after a pass

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
build="$root/build/${PRESET:-uefi-debug}"
dir="${1:-$build/vmware/uhci-vmware}"
vmx="$dir/uhci-vmware.vmx"
type="${VMRUN_T:-ws}"

if [ ! -e /dev/vmmon ]; then
    echo "uhci-vmware.sh: VMware's vmmon module is not loaded (sudo modprobe vmmon)" >&2
    exit 1
fi

mkdir -p "$dir"
vmrun -T "$type" stop "$vmx" hard >/dev/null 2>&1 || true

for old in "${dir:?}"/dos64.vmdk "${dir:?}"/com1.log "${dir:?}"/*.nvram "${dir:?}"/vmware*.log; do
    [ -e "$old" ] && rm "$old"
done

# DOS64's disk, its AUTOEXEC.BAT switching the machine off once the USB devices are enumerated.
image="$dir/dos64.img"
PRESET="${PRESET:-uefi-debug}" "$root/tests/lemu/vms/make-disk.sh" "$image" >/dev/null
printf '%s\r\n' '@echo off' 'echo ---- UHCI-VMWARE > COM1' 'reboot /p' >"$dir/AUTOEXEC.BAT"
mcopy -o -i "$image@@1M" "$dir/AUTOEXEC.BAT" ::/AUTOEXEC.BAT
qemu-img convert -f raw -O vmdk "$image" "$dir/dos64.vmdk"
rm "$image" "$dir/AUTOEXEC.BAT"

# The PCI bridges Workstation gives a new machine: without them it puts the USB controllers on the root bus. No xHCI
# controller, which would take the full speed devices from UHCI.
cat >"$vmx" <<VMX
.encoding = "UTF-8"
config.version = "8"
virtualHW.version = "19"
displayName = "uhci-vmware"
guestOS = "other-64"
firmware = "efi"
uefi.secureBoot.enabled = "FALSE"
memsize = "1024"
numvcpus = "1"
pciBridge0.present = "TRUE"
pciBridge4.present = "TRUE"
pciBridge4.virtualDev = "pcieRootPort"
pciBridge4.functions = "8"
pciBridge5.present = "TRUE"
pciBridge5.virtualDev = "pcieRootPort"
pciBridge5.functions = "8"
pciBridge6.present = "TRUE"
pciBridge6.virtualDev = "pcieRootPort"
pciBridge6.functions = "8"
pciBridge7.present = "TRUE"
pciBridge7.virtualDev = "pcieRootPort"
pciBridge7.functions = "8"
sata0.present = "TRUE"
sata0:0.present = "TRUE"
sata0:0.fileName = "dos64.vmdk"
ethernet0.present = "FALSE"
sound.present = "FALSE"
floppy0.present = "FALSE"
serial0.present = "TRUE"
serial0.fileType = "file"
serial0.fileName = "com1.log"
usb.present = "TRUE"
ehci.present = "TRUE"
mouse.vusb.enable = "TRUE"
mouse.vusb.useBasicMouse = "FALSE"
keyboard.vusb.enable = "TRUE"
msg.autoAnswer = "TRUE"
VMX

vmrun -T "$type" start "$vmx" nogui

# DOS64 switches itself off when AUTOEXEC.BAT runs.
for _ in $(seq 1 90); do
    vmrun -T "$type" list | grep -F "$vmx" >/dev/null || break
    sleep 2
done

if vmrun -T "$type" list | grep -F "$vmx" >/dev/null; then
    vmrun -T "$type" stop "$vmx" hard || true
    echo "uhci-vmware.sh: the machine did not switch itself off in 3 minutes; see $dir" >&2
    exit 1
fi

log="$(tr -d '\r' <"$dir/com1.log")"
grep -E '^\[(uhci|ehci)\]|uhci[0-9]' <<<"$log" || true

fail=0
check() {
    if eval "$2"; then echo "PASS: $1"; else echo "FAIL: $1"; fail=1; fi
}

check "the UHCI controller starts" 'grep -q "^\[uhci\] controller .*ports, polled" <<<"$log"'
check "no UHCI controller fails" '! grep -q "does not start" <<<"$log"'
check "VMware's mouse on UHCI" 'grep -q "^\[usb\] uhci0:1: mouse" <<<"$log"'
check "VMware's hub on UHCI" 'grep -q "^\[usb\] uhci0:2: hub" <<<"$log"'
check "VMware's keyboard behind the hub" 'grep -q "^\[usb\] uhci0:2\.1: keyboard" <<<"$log"'
check "AUTOEXEC.BAT ran" 'grep -q "^---- UHCI-VMWARE" <<<"$log"'

# After a pass, the machine goes, unless KEEP=1.
if [ "$fail" = 0 ] && [ "${KEEP:-0}" != 1 ]; then
    vmrun -T "$type" deleteVM "$vmx" >/dev/null 2>&1 || true
    rm -r "${dir:?}"
fi

exit "$fail"