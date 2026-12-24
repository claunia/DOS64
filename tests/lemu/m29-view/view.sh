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
# M29's full-screen view of DEBUG, run without a person: DEBUG's .VIEW on DBGSRC.EXE, which the SDK built with -g,
# driven by its keys, its screen read after each through the kernel's debug monitor.
#
# Usage: tests/lemu/m29-view/view.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh whose AUTOEXEC.BAT runs DEBUG C:\TESTS\DBGSRC.EXE at the
# keyboard, then switches off. The keys go through QEMU's monitor (sendkey); the screen is read with the debug
# monitor's "screen" command on COM1. In the view: .BP dbgsrc_compute typed on its command line; F9 runs to it; F8
# steps over the line with the inlined call, F7 into dbgsrc_square, Alt+F8 out of it; Down three times and F2 set a
# breakpoint on the function's last line, F9 runs to it; .W dbgsrc_total is watched; F6 goes to the call stack and Down
# chooses main's frame; D @dbgsrc_word L 8 dumps memory in the output pane; Shift+F6 twice and PgDn scroll the
# registers pane to the vector registers, PgUp back; Alt+X leaves the view, and Q ends DEBUG.
# Each step checks the screen: the title bar's file and line, the source line marked, the call stack, the locals, the
# watches and the output.
#
# Prints a line for each check, and exits with the number that failed. The lines are found in tests/sdk/dbgsrc/dbgsrc.c
# by their "L:" marks. Its files are in build/<preset>/lemu/m29-view: once every check has passed, only serial.log and
# screens.log, the screens read, stay there.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM
#   NAME     the VM's name (default: dos64-m29-view)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
work="$root/build/$preset/lemu/m29-view"
vars="$work/vars.fd"
log="$work/serial.log"
screens="$work/screens.log"
source="$root/tests/sdk/dbgsrc/dbgsrc.c"

rm -rf "$work"
mkdir -p "$work"

# The sockets of QEMU's monitor and of COM1, where their paths are short enough for sockets'.
sockets="$(mktemp -d)"
monitor="$sockets/monitor.sock"
serial="$sockets/serial.sock"
trap 'rm -rf "$sockets"' EXIT
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null

# The program's debug file, where its debug package puts it.
symbols="$root/build/$preset/symbols"
mmd -i "$boot@@1M" ::/DOS64/SYMBOLS 2>/dev/null
mcopy -s -o -i "$boot@@1M" "$symbols/DBGSRC.EXE" ::/DOS64/SYMBOLS/

printf '%s\r\n' 'PATH C:\DOS64' 'ECHO VIEW-BEGIN > AUX' 'DEBUG C:\TESTS\DBGSRC.EXE' 'ECHO VIEW-EXIT %? > AUX' \
    'REBOOT /P' >"$batch"
mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

# The line of dbgsrc.c that ends with the mark L:<name>.
line()
{
    grep -n "// L:$1\$" "$source" | cut -d: -f1
}

compute="$(line compute)"
call_square="$(line call-square)"
square="$(line square)"
compute_return="$(line compute-return)"

rm -f "$log" "$screens"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-300}" "$qemu" -name "${NAME:-dos64-m29-view}" -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" \
    -chardev "socket,id=com1,path=$serial,server=on,wait=off,logfile=$log" -serial chardev:com1 -serial null \
    -device ahci,id=ahci -drive "if=none,id=boot,format=raw,file=$boot" \
    -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -monitor "unix:$monitor,server,nowait" "$@" &
vm=$!

failed=0

# Waits until the log has <pattern>, or the VM is gone.
wait_log()
{
    for _ in $(seq 1 600); do
        grep -q "$1" "$log" 2>/dev/null && return 0
        kill -0 "$vm" 2>/dev/null || return 1
        sleep 0.5
    done

    return 1
}

# Sends keys to the VM, one QEMU key name each.
keys()
{
    for k in "$@"; do
        echo "sendkey $k" | socat - "UNIX-CONNECT:$monitor" >/dev/null 2>&1
        sleep 0.15
    done
}

# Types <text> at the keyboard, then Enter.
type_line()
{
    local text="$1" c k

    for ((i = 0; i < ${#text}; i++)); do
        c="${text:i:1}"

        case "$c" in
            [a-z0-9]) k="$c" ;;
            [A-Z]) k="shift-${c,,}" ;;
            ' ') k=spc ;;
            .) k=dot ;;
            ,) k=comma ;;
            :) k=shift-semicolon ;;
            @) k=shift-2 ;;
            _) k=shift-minus ;;
            =) k=equal ;;
            \\) k=backslash ;;
            *) echo "type_line: no key for '$c'" >&2; continue ;;
        esac

        keys "$k"
    done

    keys ret
}

# Reads the screen through the debug monitor: its rows on standard output, and in screens.log.
screen()
{
    local before

    before="$(grep -c 'screen end' "$log" 2>/dev/null)"
    printf 'screen\r' | socat - "UNIX-CONNECT:$serial" >/dev/null 2>&1

    for _ in $(seq 1 40); do
        [ "$(grep -c 'screen end' "$log" 2>/dev/null)" -gt "$before" ] && break
        sleep 0.25
    done

    tr -d '\r' <"$log" | awk '/\[monitor\] screen [0-9]+x[0-9]+ begin/ { n = 0; delete rows; next }
        /\[monitor\] screen end/ { last = n; for(i = 0; i < n; i++) keep[i] = rows[i]; next }
        /^\[screen\] ?/ { sub(/^\[screen\] ?/, ""); rows[n++] = $0 }
        END { for(i = 0; i < last; i++) print keep[i] }' | tee -a "$screens"
    echo '----' >>"$screens"
}

# A check passes when the screen comes to show each of the patterns, read again for a few seconds until it does.
expect()
{
    local name="$1" shown missing
    shift

    for _ in $(seq 1 20); do
        shown="$(screen)"
        missing=""

        for pattern in "$@"; do
            grep -Eiq -- "$pattern" <<<"$shown" || missing="$pattern"
        done

        [ -z "$missing" ] && break
        sleep 0.5
    done

    if [ -z "$missing" ]; then
        echo "PASS: $name"
    else
        echo "FAIL: $name (no \"$missing\")"
        failed=$((failed + 1))
    fi
}

# DEBUG's prompt, once the program is loaded.
if wait_log 'VIEW-BEGIN'; then
    expect 'DEBUG waits at its prompt' '^-$'

    type_line '.VIEW'
    expect '.VIEW shows the view' 'DEBUG  DBGSRC\.EXE' ' Registers ' ' Call stack ' ' Locals ' ' Memory ' \
        ' Output ' ' Watches ' 'F1=Help  F2=Break' ' RIP [0-9A-F]{16}' 'NV UP EI'

    type_line '.BP dbgsrc_compute'
    expect 'a command typed in the view writes to the output pane' '^-\.BP dbgsrc_compute' 'Breakpoint 1 at '

    keys f9
    expect 'F9 runs to the breakpoint' "DBGSRC\\.C:$compute *\$" \
        "$compute +int doubled = dbgsrc_twice\\(value\\);" 'dbgsrc_compute\(value=3\)' 'main\(' 'int value = 3'

    keys f8
    expect 'F8 steps over the line' "DBGSRC\\.C:$call_square *\$" '^-\.N'

    keys f7
    expect 'F7 steps into the call' "DBGSRC\\.C:$square *\$" 'dbgsrc_square\(value=6\)' '^-\.S'

    keys alt-f8
    expect 'Alt+F8 steps out of it' "DBGSRC\\.C:$call_square *\$" '^-\.O'

    keys down down down f2
    expect 'F2 sets a breakpoint at the cursor' "^-\\.BP DBGSRC\\.C:$compute_return" 'Breakpoint 2 at '

    keys f9
    expect 'F9 runs to it' "DBGSRC\\.C:$compute_return *\$" "$compute_return +return squared \\+ length;" \
        'int squared = 36'

    type_line '.W dbgsrc_total'
    expect 'the watched expression shows in its pane' '0 dbgsrc_total = \(volat'

    keys f6 down
    expect 'the call stack chooses the caller' '>1 +main\(' 'int result'

    type_line 'D @dbgsrc_word L 8'
    expect 'a one-letter command writes to the output pane' '^-D @dbgsrc_word L 8' 'debugged'

    # The registers pane, two panes before the call stack, goes on with the vector registers.
    keys shift-f6 shift-f6 pgdn
    expect 'the registers pane scrolls to the vector registers' ' FCW +037F' ' MXCSR 1F80' \
        ' (XMM|YMM|ZMM)0 +[0-9A-F]{16}'

    keys pgup
    expect 'and back to the general ones' ' RAX [0-9A-F]{16}'

    keys alt-x
    expect 'Alt+X leaves the view for the prompt' '^-$'
    type_line 'Q'
fi

wait "$vm"

out="$(tr -d '\r' <"$log")"

if grep -q 'VIEW-EXIT 0' <<<"$out"; then
    echo "PASS: DEBUG ends"
else
    echo "FAIL: DEBUG ends"
    failed=$((failed + 1))
fi

if grep -Eq 'Exception [0-9A-F]{2}|panic|PANIC' <<<"$out"; then
    echo "FAIL: nothing faults"
    failed=$((failed + 1))
else
    echo "PASS: nothing faults"
fi

# Once every check has passed, the disks go and the logs stay (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m29-view

exit "$failed"