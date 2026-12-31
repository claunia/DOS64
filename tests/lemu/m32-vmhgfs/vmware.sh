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
# The m32-vmhgfs scenario: DOS64 in a VMware Workstation or Player virtual machine of its own, VMHGFS.IFS connecting a
# folder of the host shared with it. Makes the machine in a scratch directory (a FAT disk of DOS64 from make-disk.sh,
# as a VMDK, whose AUTOEXEC.BAT runs VMHGFS.BAT; UEFI firmware; COM1 to a file; the shared folder "m32"), runs it
# without a window, waits for it to switch itself off, then checks COM1's transcript and the folder: what DOS64 copied
# to the host and from it, made, renamed and deleted there. VMware's kernel module, vmmon, must be loaded.
#
# Usage: tests/lemu/m32-vmhgfs/vmware.sh [scratch directory]   (default: build/<preset>/vmware/m32-vmhgfs)
#
# Environment:
#   PRESET   build preset whose packages to use (default: uefi-debug)
#   VMRUN_T  vmrun's host type: ws or player (default: ws)
#   KEEP     1 keeps the machine and its folder; by default they are deleted after a pass

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
here="$root/tests/lemu/m32-vmhgfs"
build="$root/build/${PRESET:-uefi-debug}"
dir="${1:-$build/vmware/m32-vmhgfs}"
vmx="$dir/m32-vmhgfs.vmx"
share="$dir/share"
type="${VMRUN_T:-ws}"

if [ ! -e /dev/vmmon ]; then
    echo "vmware.sh: VMware's vmmon module is not loaded (sudo modprobe vmmon)" >&2
    exit 1
fi

mkdir -p "$dir"
vmrun -T "$type" stop "$vmx" hard >/dev/null 2>&1 || true

# What an earlier run left, but the machine's file.
if [ -d "${share:?}" ]; then
    chmod -R u+w "${share:?}"
    rm -r "${share:?}"
fi

for old in "${dir:?}"/dos64.vmdk "${dir:?}"/com1.log "${dir:?}"/*.nvram "${dir:?}"/vmware*.log; do
    [ -e "$old" ] && rm "$old"
done

# The folder the host shares: a long name, a tree, and a file DOS64 makes read-only.
mkdir -p "$share/Tree/Sub dir"
printf 'Hello from the host.\r\n' > "$share/Long file name.txt"
printf 'deep\r\n' > "$share/Tree/Sub dir/Deep file.txt"
printf 'top\r\n' > "$share/Tree/TOP.TXT"
printf 'read only\r\n' > "$share/RO.TXT"

# DOS64's disk, its AUTOEXEC.BAT the scenario's.
image="$dir/dos64.img"
PRESET="${PRESET:-uefi-debug}" "$root/tests/lemu/vms/make-disk.sh" "$image" >/dev/null
mcopy -o -i "$image@@1M" "$here/AUTOEXEC.BAT" ::/AUTOEXEC.BAT
mcopy -o -i "$image@@1M" "$here/VMHGFS.BAT" ::/VMHGFS.BAT
qemu-img convert -f raw -O vmdk "$image" "$dir/dos64.vmdk"
rm "$image"

cat > "$vmx" <<VMX
.encoding = "UTF-8"
config.version = "8"
virtualHW.version = "19"
displayName = "m32-vmhgfs"
guestOS = "other-64"
firmware = "efi"
uefi.secureBoot.enabled = "FALSE"
memsize = "1024"
numvcpus = "1"
sata0.present = "TRUE"
sata0:0.present = "TRUE"
sata0:0.fileName = "dos64.vmdk"
ethernet0.present = "FALSE"
usb.present = "FALSE"
sound.present = "FALSE"
floppy0.present = "FALSE"
serial0.present = "TRUE"
serial0.fileType = "file"
serial0.fileName = "com1.log"
isolation.tools.hgfs.disable = "FALSE"
sharedFolder.maxNum = "1"
sharedFolder0.present = "TRUE"
sharedFolder0.enabled = "TRUE"
sharedFolder0.readAccess = "TRUE"
sharedFolder0.writeAccess = "TRUE"
sharedFolder0.hostPath = "$share"
sharedFolder0.guestName = "m32"
sharedFolder0.expiration = "never"
msg.autoAnswer = "TRUE"
VMX

vmrun -T "$type" start "$vmx" nogui

# DOS64 switches itself off when its steps are done.
for _ in $(seq 1 300); do
    vmrun -T "$type" list | grep -F "$vmx" >/dev/null || break
    sleep 2
done

if vmrun -T "$type" list | grep -F "$vmx" >/dev/null; then
    vmrun -T "$type" stop "$vmx" hard || true
    echo "vmware.sh: the machine did not switch itself off in 10 minutes; see $dir" >&2
    exit 1
fi

transcript="$(sed -n '/---- VMHGFS BEGIN/,/---- VMHGFS END/p' "$dir/com1.log" | tr -d '\r')"
echo "$transcript"

fail=0
check() {
    if eval "$2"; then echo "PASS: $1"; else echo "FAIL: $1"; fail=1; fi
}

check "the shared folder is listed" 'grep -q "^m32 *Disk" <<<"$transcript"'
check "TYPE reads the host's file" 'grep -q "^Hello from the host." <<<"$transcript"'
check "COPY to the host" 'cmp -s "$share/Copied from DOS64.IFS" "$build/stage-live/DOS64/VMHGFS.IFS"'
check "XCOPY from the host" 'grep -qi "C:\\\\TREE\\\\SUB DIR\\\\DEEP FILE.TXT" <<<"$transcript"'
check "XCOPY to the host" 'diff -r "$share/Tree" "$share/Tree back" >/dev/null'
check "MD, REN, DEL and RD" '[ ! -e "$share/New Folder" ] && [ -d "$share/Kept folder" ]'
check "ATTRIB +R takes the write permission" '[ ! -w "$share/RO.TXT" ]'
check "the host's root as a drive" 'grep -q "^read only" <<<"$transcript"'
url="$(sed -n '/VMWARE URL/,/NET USE DELETE/p' <<<"$transcript")"
check "vmware:// names a directory of the share" 'grep -q "^TOP.TXT" <<<"$url"'

# After a pass, the machine and its folder go, unless KEEP=1.
if [ "$fail" = 0 ] && [ "${KEEP:-0}" != 1 ]; then
    vmrun -T "$type" deleteVM "$vmx" >/dev/null 2>&1 || true
    chmod -R u+w "${dir:?}"
    rm -r "${dir:?}"
fi

exit "$fail"