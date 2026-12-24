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
# M29's source-level debugging, run without a person: DEBUG's source stepping, breakpoints with conditions and hit
# counts, a watchpoint on a variable and Ctrl+Break, on DBGSRC.EXE, which the SDK built with -g; and a breakpoint set
# before the program is loaded, on a function of the DLL it is linked with, on DBGTEST.EXE and TESTDLL.DLL.
#
# Usage: tests/lemu/m29-source/source.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh with an AUTOEXEC.BAT that runs DEBUG twice, its commands from a
# file and its output to COM1, then switches off:
#
# 1. DEBUG C:\TESTS\DBGSRC.EXE SPIN: breakpoints on dbgsrc_compute, on a line of the loop with IF i == 3 and on another
#    with HITS 5; G stops at the function, .SRC lists the lines around it and .SRC again the next ones, .S steps into
#    the inlined dbgsrc_twice, .N out of it and to the call of dbgsrc_square, .S into it, .O back, .N to the call of
#    strlen, which has no debugging information, and .S over it; G stops at the condition's line in the fourth turn of
#    the loop, .WP dbgsrc_total watches the variable, G stops on its write, G at the fifth hit of the other line; .BD
#    disables that one, .SRC DBGSRC.C:<line> lists it, and G runs to the loop without system calls, which the script
#    stops with Ctrl+Break (QEMU's sendkey, once DBGSRC says it spins); E sets the variable that ends the loop, and G
#    runs the program to its end.
# 2. DEBUG alone: .BP testdll_add, pending, then N and L load DBGTEST.EXE DEBUG, with TESTDLL.DLL, where the breakpoint
#    is found; G stops at the program's INT 3, G at the breakpoint in the DLL, .O returns to the program, and G runs it
#    to its end.
#
# Prints the log between SRC-BEGIN and SRC-END, then a line for each check, and exits with the number that failed. The
# lines DEBUG stops at are found in tests/sdk/dbgsrc/dbgsrc.c by their "L:" marks.
# Its files are in build/<preset>/lemu/m29-source: once every check has passed, only serial.log stays there.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM
#   NAME     the VM's name (default: dos64-m29-source)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
state="$root/build/$preset/lemu"
work="$state/m29-source"
vars="$work/vars.fd"
log="$work/serial.log"
source="$root/tests/sdk/dbgsrc/dbgsrc.c"

rm -rf "$work"
mkdir -p "$work"

# The monitor's socket, for Ctrl+Break, where its path is short enough for a socket's.
sockets="$(mktemp -d)"
monitor="$sockets/monitor.sock"
trap 'rm -rf "$sockets"' EXIT
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null

# The build split the programs' debugging information from them as it staged them: their debug files go where their
# debug package puts them, in \DOS64\SYMBOLS, where DEBUG finds them.
symbols="$root/build/$preset/symbols"
mmd -i "$boot@@1M" ::/DOS64/SYMBOLS 2>/dev/null
mcopy -s -o -i "$boot@@1M" "$symbols/DBGSRC.EXE" "$symbols/DBGTEST.EXE" "$symbols/TESTDLL.DLL" ::/DOS64/SYMBOLS/

# The line of dbgsrc.c that ends with the mark L:<name>.
line()
{
    grep -n "// L:$1\$" "$source" | cut -d: -f1
}

compute="$(line compute)"
twice="$(line twice)"
call_square="$(line call-square)"
square="$(line square)"
call_strlen="$(line call-strlen)"
compute_return="$(line compute-return)"
loop_print="$(line loop-print)"
loop_total="$(line loop-total)"
spin="$(line spin)"

printf '%s\r\n' '.BP dbgsrc_compute' ".BP DBGSRC.C:$loop_total IF i == 3" ".BP DBGSRC.C:$loop_print HITS 5" '.BL' 'G' \
    '.SRC' '.SRC' '.S' '.N' '.N' '.S' '.O' '.N' '.S' 'G' '.WP dbgsrc_total' 'G' '.WPC 0' 'G' '.BD 3' '.BL' \
    ".SRC DBGSRC.C:$loop_print" 'G' 'E @dbgsrc_release 1' 'G' 'Q' >"$work/srccmds.txt"

printf '%s\r\n' '.BP testdll_add' '.BL' 'N C:\TESTS\DBGTEST.EXE DEBUG' 'L' '.BL' 'G' 'G' '.O' '.BC *' '.BL' 'G' 'Q' \
    >"$work/dllcmds.txt"

printf '%s\r\n' 'PATH C:\DOS64' 'ECHO SRC-BEGIN > AUX' 'ECHO == source > AUX' \
    'DEBUG C:\TESTS\DBGSRC.EXE SPIN < C:\SRCCMDS.TXT > AUX' 'ECHO EXIT %? > AUX' 'ECHO == dll > AUX' \
    'DEBUG < C:\DLLCMDS.TXT > AUX' 'ECHO EXIT %? > AUX' 'ECHO SRC-END > AUX' 'REBOOT /P' >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT
mcopy -o -i "$boot@@1M" "$work/srccmds.txt" ::/SRCCMDS.TXT
mcopy -o -i "$boot@@1M" "$work/dllcmds.txt" ::/DLLCMDS.TXT

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-300}" "$qemu" -name "${NAME:-dos64-m29-source}" -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -monitor "unix:$monitor,server,nowait" "$@" &
vm=$!

# Ctrl+Break, once DBGSRC spins in its loop without system calls.
for _ in $(seq 1 600); do
    grep -q 'DBGSRC: spinning' "$log" 2>/dev/null && break
    kill -0 "$vm" 2>/dev/null || break
    sleep 0.5
done

sleep 2
echo 'sendkey ctrl-pause' | socat - "UNIX-CONNECT:$monitor" >/dev/null 2>&1
wait "$vm"

out="$(tr -d '\r' <"$log")"
sed -n '/SRC-BEGIN/,/SRC-END/p' <<<"$out"

failed=0

# A check passes when <pattern> is found at least <count> times.
check()
{
    local found

    found="$(grep -Ec "$3" <<<"$out")"

    if [ "$found" -ge "$2" ]; then
        echo "PASS: $1"
    else
        echo "FAIL: $1 ($found of $2)"
        failed=$((failed + 1))
    fi
}

# A check passes when <pattern> is not found.
none()
{
    if grep -Eq "$2" <<<"$out"; then
        echo "FAIL: $1"
        failed=$((failed + 1))
    else
        echo "PASS: $1"
    fi
}

# A check passes when the first line matching <first> comes before the first matching <second>.
before()
{
    local a b

    a="$(grep -nE "$2" <<<"$out" | head -1 | cut -d: -f1)"
    b="$(grep -nE "$3" <<<"$out" | head -1 | cut -d: -f1)"

    if [ -n "$a" ] && [ -n "$b" ] && [ "$a" -lt "$b" ]; then
        echo "PASS: $1"
    else
        echo "FAIL: $1 (lines ${a:-none} and ${b:-none})"
        failed=$((failed + 1))
    fi
}

at='[0-9A-F]{16}  [a-z_]+\+[0-9A-F]+  .*dbgsrc\.c'

check 'a breakpoint on a function' 1 "^-*Breakpoint 1 at $at:$compute\$"
check 'a breakpoint on a line, with a condition' 1 "^-*Breakpoint 2 at $at:$loop_total\$"
check 'and one with a hit count' 1 "^-*Breakpoint 3 at $at:$loop_print\$"
check '.BL lists them' 1 "^-*2   enabled   DBGSRC\\.C:$loop_total IF i == 3  hits 0\$"
check 'G stops at the function' 1 '^-*Breakpoint 1, hit 1$'
check 'a stop shows the source line' 1 "^ +$compute  +int doubled = dbgsrc_twice\\(value\\);"
check '.SRC lists the lines around the stop, marked, with its breakpoint' 1 \
    "^-*>\\*   $compute  +int doubled = dbgsrc_twice\\(value\\);"
check 'and starts five lines before it' 1 "^-*     $((compute - 5))  "
check '.SRC again lists the next ten, with the breakpoints on the loop' 2 \
    "^-* \\*   ($loop_print  +printf|$loop_total  +dbgsrc_total \\+= i;)"
check '.SRC DBGSRC.C:line marks the program'"'"'s line and the disabled breakpoint there' 1 \
    "^-*>-   $loop_print  +printf"
check '.S steps into the inlined function' 1 '^ +in dbgsrc_twice, inlined into dbgsrc_compute$'

# Where each stop was, in order: the function, .S into the inlined call, .N out of it and to the call, .S into
# dbgsrc_square, .O back, .N to strlen, .S over it; the condition, the watchpoint, the hit count, Ctrl+Break; then the
# program's INT 3, the breakpoint in the DLL and .O back.
stops="$(grep -E '^-*[0-9A-F]{16}  [^ ]+  [^ ]+:[0-9]+$' <<<"$out" | sed -E 's/.*[\\/]//' | tr '\n' ' ')"
expected="dbgsrc\\.c:$compute dbgsrc\\.c:$twice dbgsrc\\.c:$compute dbgsrc\\.c:$call_square dbgsrc\\.c:$square"
expected+=" dbgsrc\\.c:$call_square dbgsrc\\.c:$call_strlen dbgsrc\\.c:$compute_return dbgsrc\\.c:$loop_total"
expected+=" dbgsrc\\.c:[0-9]+ dbgsrc\\.c:$loop_print dbgsrc\\.c:$spin dbgtest\\.c:[0-9]+ testdll\\.c:[0-9]+"
expected+=" dbgtest\\.c:[0-9]+ "

if [[ "$stops" =~ ^$expected$ ]]; then
    echo "PASS: the steps and stops are at the lines expected"
else
    echo "FAIL: the steps and stops are at the lines expected"
    echo "      found:    $stops"
    echo "      expected: $expected"
    failed=$((failed + 1))
fi

check 'the condition stops it once' 1 '^-*Breakpoint 2, hit 1$'
before 'in the fourth turn of the loop' 'DBGSRC: iteration 3' 'Breakpoint 2, hit 1'
before 'and not after it' 'Breakpoint 2, hit 1' 'DBGSRC: iteration 4'
check 'a watchpoint on the variable' 1 '^-*Watchpoint 0: write of 4 bytes at [0-9A-F]{16}, dbgsrc_total$'
check 'stops on its write' 1 '^-*Watchpoint 0 \(write at [0-9A-F]{16}\) dbgsrc_total$'
check 'the hit count stops it at the fifth hit' 1 '^-*Breakpoint 3, hit 5$'
before 'before the fifth turn prints' 'Breakpoint 3, hit 5' 'DBGSRC: iteration 4'
check '.BD disables it' 1 "^-*3   disabled  DBGSRC\\.C:$loop_print HITS 5  hits 5\$"
before 'Ctrl+Break stops the loop' 'DBGSRC: spinning' '^-*Stopped by Ctrl\+Break$'
check 'and the program ends once DEBUG sets the variable' 1 '^-*DBGSRC: result 44, total 15$'
check 'a breakpoint waits for the DLL' 1 '^-*Breakpoint 1 pending: testdll_add is in no image loaded$'
check 'and is found in it once the program is loaded' 1 '^ +[0-9A-F]{16}  testdll_add\+[0-9A-F]+  .*testdll\.c:[0-9]+$'
check 'G stops in the DLL' 2 '^-*Breakpoint 1, hit 1$'
check 'both programs end normally' 2 'Program terminated normally \(0\)'
check 'and DEBUG with them' 2 '^-*EXIT 0$'
none 'nothing faults, no command is refused' 'Exception [0-9A-F]{2}|panic|PANIC|\^ Error'

# Once every check has passed, the disks go and the log stays (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m29-source

exit "$failed"