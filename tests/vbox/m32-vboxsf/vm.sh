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
# The m32-vboxsf scenario's VirtualBox virtual machine, of its own: DOS64's FAT disk with the scenario's batch files,
# UEFI, COM1 a Unix socket that serial.py logs, and two shared folders of the host, Projects and ReadOnly (read-only),
# made by content.py. VBoxManage drives it headless: keys typed with keyboardputstring, the console read with the debug
# monitor's "screen" command on COM1. See README.md.
#
# Usage: tests/vbox/m32-vboxsf/vm.sh content | disk | create | start | wait <text> [seconds] | type <text> | screen |
#                                    results | compare | stop | destroy
#
# Environment:
#   VBOX_DIR  where the disk, the folders and the logs go (default: build/uefi-debug/vbox/m32-vboxsf)
#   VM_NAME   the virtual machine's name (default: m32-vboxsf); no other machine is ever touched

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(git -C "$here" rev-parse --show-toplevel)"
dir="${VBOX_DIR:-$root/build/uefi-debug/vbox/m32-vboxsf}"
vm="${VM_NAME:-m32-vboxsf}"
log="$dir/serial.log"
fifo="$dir/serial.in"

crlf() { sed 's/$/\r/' "$1"; }

serial_lines() { tr -d '\r' < "$log"; }

case "${1:-}" in
    content)
        rm -rf "$dir/Projects" "$dir/ReadOnly"
        mkdir -p "$dir/Projects" "$dir/ReadOnly"
        python3 -I "$here/content.py" "$dir/Projects" "$dir/ReadOnly"
        ;;
    disk)
        mkdir -p "$dir"
        rm -f "$dir/dos64.img"
        "$root/tests/lemu/vms/make-disk.sh" "$dir/dos64.img" >/dev/null

        for f in AUTOEXEC.BAT VBOXTEST.BAT RUN.BAT; do
            crlf "$here/$f" > "$dir/$f"
            mcopy -o -i "$dir/dos64.img@@1M" "$dir/$f" "::/$f"
        done

        if VBoxManage showmediuminfo disk "$dir/dos64.vdi" >/dev/null 2>&1; then
            VBoxManage closemedium disk "$dir/dos64.vdi" --delete
        fi

        rm -f "$dir/dos64.vdi"
        VBoxManage convertfromraw "$dir/dos64.img" "$dir/dos64.vdi" --format VDI
        rm -f "$dir/dos64.img"
        ;;
    create)
        VBoxManage createvm --name "$vm" --ostype Other_64 --basefolder "$dir" --register
        VBoxManage modifyvm "$vm" --firmware efi --memory 1024 --cpus 2 --graphicscontroller vmsvga --vram 16 \
            --audio-enabled off --usb-ohci off --usb-ehci off --usb-xhci off --nic1 none \
            --uart1 0x3F8 4 --uart-mode1 server "$dir/serial.sock" --boot1 disk --boot2 none --boot3 none \
            --boot4 none
        VBoxManage storagectl "$vm" --name SATA --add sata --controller IntelAhci --portcount 1
        VBoxManage storageattach "$vm" --storagectl SATA --port 0 --device 0 --type hdd --medium "$dir/dos64.vdi"
        VBoxManage sharedfolder add "$vm" --name Projects --hostpath "$dir/Projects" --automount \
            --auto-mount-point P:
        VBoxManage sharedfolder add "$vm" --name ReadOnly --hostpath "$dir/ReadOnly" --readonly
        ;;
    start)
        rm -f "$log" "$fifo"
        : > "$log"
        VBoxManage startvm "$vm" --type headless
        nohup python3 -I "$here/serial.py" "$dir/serial.sock" "$log" "$fifo" >"$dir/serial.err" 2>&1 &
        echo $! > "$dir/serial.pid"
        ;;
    wait)
        # Waits for a line of the serial log holding the text, 300 seconds at most by default.
        text="$2"
        deadline=$((SECONDS + ${3:-300}))

        until serial_lines | grep -qF -- "$text"; do
            if [ $SECONDS -ge $deadline ]; then
                echo "vm.sh: no \"$text\" on COM1" >&2
                exit 1
            fi

            sleep 1
        done
        ;;
    type)
        VBoxManage controlvm "$vm" keyboardputstring "$2"
        VBoxManage controlvm "$vm" keyboardputscancode 1c 9c
        ;;
    screen)
        # The debug monitor's dump of the console, between its begin and end lines.
        start=$(serial_lines | grep -c "screen end" || true)
        printf 'screen\r' > "$fifo"

        for _ in $(seq 100); do
            [ "$(serial_lines | grep -c "screen end" || true)" -gt "$start" ] && break
            sleep 0.1
        done

        serial_lines | awk -v n="$start" '/\[monitor\] screen .* begin/ { seen++ } seen > n && /\[screen\]/' |
            sed 's/^\[screen\] \{0,1\}//'
        ;;
    results)
        serial_lines | sed -n '/\[vboxtest\] start/,/\[vboxtest\] done/p' | grep -v '^\['
        ;;
    compare)
        # The host's side of what DOS64 did.
        p="$dir/Projects"
        status=0
        check() {
            if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; status=1; fi
        }
        check "large.bin copied to C: and back" "cmp -s '$p/large.bin' '$p/Copied back.bin'"
        check "COMMAND.COM copied from C:" "cmp -s '$root/build/uefi-debug/stage-live/COMMAND.COM' '$p/COMMAND.COM'"
        check "Sub Dir copied to C: and back with XCOPY" "diff -r '$p/Sub Dir' '$p/From DOS64'"
        check "the note written, renamed and copied" "[ \"\$(tr -d '\r' < '$p/Kept note.txt')\" = 'Written by DOS64.' ]"
        check "the folder made by DOS64 removed" "[ ! -e '$p/New folder made by DOS64' ]"
        check "TEMPDIR made and removed" "[ ! -e '$p/TEMPDIR' ]"
        check "nothing written to ReadOnly" "[ \"\$(ls '$dir/ReadOnly')\" = 'Read me.txt' ]"
        exit $status
        ;;
    stop)
        VBoxManage controlvm "$vm" poweroff 2>/dev/null || true

        if [ -f "$dir/serial.pid" ]; then
            kill "$(cat "$dir/serial.pid")" 2>/dev/null || true
            rm -f "$dir/serial.pid"
        fi
        ;;
    destroy)
        "$0" stop
        sleep 2
        VBoxManage unregistervm "$vm" --delete 2>/dev/null || true
        rm -rf "$dir"
        ;;
    *)
        sed -n '20,31p' "$0"
        exit 2
        ;;
esac