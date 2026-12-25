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
# Starts one of the m31-afp scenario's AFP servers, prepared from the user's VMs (see README.md), in LEMU: Windows 2000
# Server's and Windows Server 2003's Services for Macintosh, and Mac OS 9.1's File Sharing in Japanese, Spanish and
# Italian. Each server's AFP port, 548, is forwarded to a port of the host's 127.0.0.1, which run-vm.sh's NET_GUESTFWD
# gives a DOS64 guest at an address of its own ("start-vm.sh guestfwd" prints it). It also starts the Macintosh clients
# that captured Microsoft's UAMs: they reach the Windows servers at the same addresses, through those ports.
#
# Usage: tests/lemu/m31-afp/start-vm.sh VM          start VM in the background
#        tests/lemu/m31-afp/start-vm.sh guestfwd    print the NET_GUESTFWD for a DOS64 guest
#
# VM:
#   w2000        Windows 2000 Server SP4 (Spanish)          host port 15481, guest 10.0.2.111:548
#   w2003        Windows Server 2003 Standard (Spanish)     host port 15482, guest 10.0.2.112:548
#   macos91-ja   Mac OS 9.1, Japanese                       host port 15483, guest 10.0.2.113:548
#   macos91-es   Mac OS 9.1, Spanish                        host port 15484, guest 10.0.2.114:548
#   macos91-it   Mac OS 9.1, Italian                        host port 15485, guest 10.0.2.115:548
#   macos91-install LANG
#                the English Mac OS 9.1 that installed the three, with LANG's empty or installed disk second and its
#                Developer CD (ja, es or it) as the CD: to install again, or to change an installed disk from outside
#   mac922       Mac OS 9.2.2, a client with Microsoft's UAM installed; it reaches w2000 at 10.0.2.111 and w2003 at
#                10.0.2.112 (both must run)
#   osx1028      Mac OS X 10.2.8, a client, reaching the servers in the same way
#
# Environment:
#   AFP_VMS     the prepared VMs (default: /mnt/datos2/dos64/afp-vms)
#   WRITE       1 keeps what the VM writes on its prepared disk; by default every run starts from the prepared disk
#               and forgets what it wrote (QEMU's -snapshot)
#   CAPTURE     a pcap file that gets every frame of the VM's network card (QEMU's filter-dump): on a client, its AFP
#               sessions with the servers, such as the logons of Microsoft's UAM
#   VM_NAME     the VM's name in LEMU (default: m31-afp-VM)
#   AFP_VM_PORT the host's port of w2000's AFP, the others' following it (default: 15481), so that two sets of these
#               VMs can run at once
#   DISPLAY_UI  QEMU display, such as gtk (default: none; LEMU's screenshots work without one)

set -euo pipefail

vms="${AFP_VMS:-/mnt/datos2/dos64/afp-vms}"
lemu="${LEMU_DIR:-$HOME/Development/lemu}"
dumps="/mnt/dumps/Macintosh/Development/Developer CD Series March 2001"

base="${AFP_VM_PORT:-15481}"
declare -A ports=([w2000]=$base [w2003]=$((base + 1)) [macos91-ja]=$((base + 2)) [macos91-es]=$((base + 3))
    [macos91-it]=$((base + 4)))
declare -A addresses=([w2000]=111 [w2003]=112 [macos91-ja]=113 [macos91-es]=114 [macos91-it]=115)
declare -A cds=([ja]="Disk 2 Japanese" [es]="Disk 3 Spanish" [it]="Disk 1 Italian")

vm="${1:-}"
case "$vm" in
    guestfwd)
        out=""
        for name in w2000 w2003 macos91-ja macos91-es macos91-it; do
            out+="${out:+ }10.0.2.${addresses[$name]}:548-${ports[$name]}"
        done
        echo "$out"
        exit 0
        ;;
    w2000 | w2003 | macos91-ja | macos91-es | macos91-it | macos91-install | mac922 | osx1028) ;;
    *)
        sed -n '/^# Usage:/,/^# Environment:/p' "$0" | sed '$d; s/^# \{0,1\}//' >&2
        exit 2
        ;;
esac

name="${VM_NAME:-m31-afp-$vm}"
args=(-name "$name" -display "${DISPLAY_UI:-none}")
[ "${WRITE:-0}" = 1 ] || args+=(-snapshot)
port="${ports[$vm]:-$((base + 8))}"
net="user,id=n0,hostfwd=tcp:127.0.0.1:$port-:548"
case "$vm" in
    mac922 | osx1028)
        # A client: each connection to a Windows server's address gets a netcat to the host's forward of its port 548.
        net="user,id=n0"
        for server in w2000 w2003; do
            net+=",guestfwd=tcp:10.0.2.${addresses[$server]}:548-cmd:nc 127.0.0.1 ${ports[$server]}"
        done
        ;;
esac
[ -n "${CAPTURE:-}" ] && args+=(-object "filter-dump,id=dump0,netdev=n0,file=$CAPTURE")

case "$vm" in
    w2000 | w2003)
        qemu="$lemu/build-x86_64/qemu-system-x86_64"
        nic=rtl8139
        args+=(-m 512M -accel kvm -cpu pentium3 -drive "file=$vms/$vm/disk.qcow2,format=qcow2,if=ide")
        if [ "$vm" = w2003 ]; then
            # Its activation's grace began on 2010-03-18: its clock must stay inside those 60 days, or it refuses
            # every logon until it is activated.
            args+=(-rtc base=2010-03-20T12:00:00,clock=vm)
        else
            args+=(-rtc base=localtime)
        fi
        ;;
    mac922)
        # The PMU's USB mouse, which LEMU's pointer moves where it is told; the ADB mouse of the default machine jumps.
        # The disk is an overlay of the original with Microsoft's UAM in the System Folder's AppleShare Folder.
        qemu="$lemu/build/qemu-system-ppc"
        nic=sungem
        args+=(-M mac99,via=pmu -m 512M -g 1024x768x32 -drive "file=$vms/mac922/disk.qcow2,format=qcow2,if=ide")
        ;;
    osx1028)
        qemu="$lemu/build/qemu-system-ppc"
        nic=sungem
        args+=(-M mac99,via=pmu -m 1G -g 1024x768x32
            -drive "file=$vms/base/Mac OS X 10.2.8/macosx_10.2.8.qcow2,format=qcow2,if=ide")
        ;;
    macos91-*)
        qemu="$lemu/build/qemu-system-ppc"
        nic=sungem
        args+=(-M mac99 -m 512 -g 1024x768x32)
        if [ "$vm" = macos91-install ]; then
            lang="${2:-}"
            [ -n "${cds[$lang]:-}" ] || { echo "start-vm.sh: macos91-install takes ja, es or it" >&2 && exit 2; }
            cd="$dumps/Developer CD Series March 2001 System Software Volume II ${cds[$lang]}.aif"
            args+=(-drive "file=$vms/macos91/host.qcow2,format=qcow2,if=ide,index=0"
                -drive "file=$vms/macos91/macos91-$lang.qcow2,format=qcow2,if=ide,index=1"
                -drive "file=$cd,format=aaruformat,media=cdrom,if=ide,index=2,readonly=on")
        else
            args+=(-drive "file=$vms/macos91/$vm.qcow2,format=qcow2,if=ide,index=0")
        fi
        ;;
esac

args+=(-netdev "$net" -device "$nic,netdev=n0")

mkdir -p "$vms/logs"
setsid "$qemu" "${args[@]}" > "$vms/logs/$vm.log" 2>&1 &
case "$vm" in
    mac922 | osx1028) echo "start-vm.sh: $name runs, pid $!; log $vms/logs/$vm.log" ;;
    *) echo "start-vm.sh: $name runs, pid $!; AFP on 127.0.0.1:$port; log $vms/logs/$vm.log" ;;
esac