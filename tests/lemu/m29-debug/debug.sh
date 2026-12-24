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
# M29's kernel side of debugging, run without a person: DEBUG's watchpoints and its list of the program's modules on
# DBGTEST.EXE, which is linked with TESTDLL.DLL.
#
# Usage: tests/lemu/m29-debug/debug.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh with an AUTOEXEC.BAT that runs \TESTS\DBGTEST alone (it calls
# TESTDLL.DLL, which the loader loaded with it), then DEBUG on DBGTEST DEBUG with its commands from C:\DBGCMDS.TXT and
# its output to COM1, then switches off. Under DEBUG, DBGTEST stops at an INT 3 with a variable's address in RAX, a
# buffer's in RBX and a function's in RCX; the commands watch the three (writes of 8 bytes, an execution, reads and
# writes of 4 bytes), and the program stops on its write, after a step T makes, at the function, when the kernel reads
# its own file into the buffer, when it reads two bytes of it, and on its last write; .DLL lists the program and
# TESTDLL.DLL. DBGTEST alone also runs DBGTEST STEP, whose step MOV SS holds back into the kernel's syscall entry: it
# ends by a debug exception, and the system goes on. Once DBGTEST has ended under DEBUG, G, T, P, .S, .N, .O and .P say
# that no program is running and .K and .V that none is stopped, without a fault, and L loads it again to run it once
# more. Prints the log between DBG-BEGIN and DBG-END, then a line for
# each check, and exits with the number that failed.
# Its files are in build/<preset>/lemu/m29-debug: once every check has passed, only serial.log stays there.
#
# The debug registers need a CPU that has them in the guest: KVM with -cpu host, or TCG.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
state="$root/build/$preset/lemu"
work="$state/m29-debug"
vars="$work/vars.fd"
log="$work/serial.log"

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"
commands="$work/dbgcmds.txt"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null

# Each G runs to the next stop, the last one to the end; T steps once with the watchpoints set. After the end, the
# commands that run the program or look into it say that none is running, until L loads it again.
printf '%s\r\n' 'G' '.WP RAX W 8' '.WP RCX X' '.WP RBX R 4' '.WP' 'G' 'T' 'G' 'G' 'G' 'G' '.DLL' 'G' '.WPC *' '.WP' \
    'G' 'G' 'T' 'P' '.S' '.N' '.O' '.P $rax' '.K' '.V' 'L' 'G' 'G' 'Q' >"$commands"

# PDBTEST.EXE, built with CodeView in PDBTEST.PDB beside it: its symbols and lines, a stop at its function, after its
# prologue where a breakpoint on it is, which .BL shows, then at a line of it, with its variable shown by its name.
pdb_commands="$work/pdbcmds.txt"

printf '%s\r\n' '.DLL' '.SYM pdbtest_*' '.LINE pdbtest_add' '.LINE pdbtest.c:44' '.BP pdbtest_add' '.BL' '.BC *' \
    'G @pdbtest_add' 'G @pdbtest.c:44' 'D @pdbtest_tally L 8' 'G' 'Q' >"$pdb_commands"

printf '%s\r\n' 'PATH C:\DOS64' 'ECHO DBG-BEGIN > AUX' 'CD \TESTS' 'ECHO == alone > AUX' 'DBGTEST' \
    'ECHO EXIT %? > AUX' 'ECHO == debugged > AUX' 'DEBUG C:\TESTS\DBGTEST.EXE DEBUG < C:\DBGCMDS.TXT > AUX' \
    'ECHO EXIT %? > AUX' 'ECHO == pdb > AUX' 'DEBUG C:\TESTS\PDBTEST.EXE < C:\PDBCMDS.TXT > AUX' 'ECHO EXIT %? > AUX' \
    'ECHO DBG-END > AUX' 'REBOOT /P' >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT
mcopy -o -i "$boot@@1M" "$commands" ::/DBGCMDS.TXT
mcopy -o -i "$boot@@1M" "$pdb_commands" ::/PDBCMDS.TXT

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-300}" "$qemu" -name dos64-m29-debug -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 "$@"

out="$(tr -d '\r' <"$log")"
sed -n '/DBG-BEGIN/,/DBG-END/p' <<<"$out"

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

# The value of register <name> in the first register dump after the line matching <pattern>.
register_after()
{
    sed -n "/$2/,\$p" <<<"$out" | grep -oE "$1=[0-9A-F]{16}" | head -1 | cut -d= -f2
}

check 'DBGTEST alone, and under DEBUG, passes, and again after L' 3 'DBGTEST\.EXE: all passed'
check 'the three watchpoints are set' 3 '^-*Watchpoint [0-2]: (write|execution|read or write) of [148] bytes at'
check 'the program stops on its write' 2 'Watchpoint 0 \(write at [0-9A-F]{16}\)$'
check 'and before the function runs' 1 'Watchpoint 1 \(execution at [0-9A-F]{16}\)$'
check 'and when the kernel reads into the buffer' 1 'Watchpoint 2 \(read or write at [0-9A-F]{16}\), by a system call$'
check '.DLL lists the program with its path' 1 '^-?[0-9A-F]{16} [0-9A-F]{16}  C:\\TESTS\\DBGTEST\.EXE  '
check '.DLL lists the DLL it was linked with' 1 '^[0-9A-F]{16} [0-9A-F]{16}  C:\\TESTS\\TESTDLL\.DLL  '
check 'and when the program reads the buffer, twice' 2 'Watchpoint 2 \(read or write at [0-9A-F]{16}\)$'
check 'it stops 8 times: the INT 3, a step and six watchpoints' 8 '^-?RIP=[0-9A-F]{16}'
check 'the program ends normally under DEBUG' 1 'Program terminated normally \(0\)'
check '.WPC * clears them' 1 '^-*No watchpoints$'
check 'after its end, G, T, P, .S, .N, .O and .P say no program is running' 7 '^-*No program is running$'
check 'and .K and .V that none is stopped' 2 '^-*No program is stopped$'
none 'nothing faults' 'Exception [0-9A-F]{2}|panic|PANIC'

# L loads DBGTEST again after its end: G stops at its INT 3, and the next G runs it to its end once more.
ends="$(sed -n '/== debugged/,/== pdb/p' <<<"$out" | grep -c 'Program terminated normally (0)')"

if [ "$ends" -eq 2 ]; then
    echo "PASS: L loads DBGTEST again after its end, and it runs to its end once more"
else
    echo "FAIL: L loads DBGTEST again after its end, and it runs to its end once more ($ends ends)"
    failed=$((failed + 1))
fi

# The execution watchpoint stops with RIP at the function RCX gave.
mark="$(register_after RCX '== debugged')"
at="$(register_after RIP 'Watchpoint 1 .execution')"

if [ -n "$mark" ] && [ "$mark" = "$at" ]; then
    echo "PASS: the execution watchpoint stops at the function ($at)"
else
    echo "FAIL: the execution watchpoint stops at the function (RCX $mark, RIP $at)"
    failed=$((failed + 1))
fi

# PDBTEST.EXE and its PDB.
check '.DLL names the PDB beside the program' 1 \
    '^-?[0-9A-F]{16} [0-9A-F]{16}  C:\\TESTS\\PDBTEST\.EXE  C:\\TESTS\\PDBTEST\.PDB$'
check '.SYM finds its function in the PDB' 1 '^-?[0-9A-F]{16}  function  pdbtest_add$'
check 'and its variable' 1 '^-?[0-9A-F]{16}  data      pdbtest_tally$'
check '.LINE gives the function'"'"'s file and line' 1 '^-?[0-9A-F]{16}  pdbtest_add  .*pdbtest\.c:40$'
check 'and the address of line 44' 1 'pdbtest\.c:44  [0-9A-F]{16}  pdbtest_add\+[0-9A-F]+$'
check 'D @pdbtest_tally shows its count 1 and total 0 there' 1 '^-?[0-9A-F]{16}  01 00 00 00 00 00 00 00 '
check 'PDBTEST passes under DEBUG' 1 'PDBTEST\.EXE: all passed'

pdb="$(sed -n '/== pdb/,$p' <<<"$out")"
entry="$(grep -oE '^-?[0-9A-F]{16}  function  pdbtest_add$' <<<"$pdb" | grep -oE '[0-9A-F]{16}')"
body="$(grep -oE '^ +[0-9A-F]{16}  pdbtest_add\+[0-9A-F]+' <<<"$pdb" | grep -oE '[0-9A-F]{16}')"
line="$(grep -oE 'pdbtest\.c:44  [0-9A-F]{16}' <<<"$pdb" | grep -oE '[0-9A-F]{16}')"
stops="$(grep -oE 'RIP=[0-9A-F]{16}' <<<"$pdb" | cut -d= -f2 | tr '\n' ' ')"

if [ -n "$entry" ] && [ -n "$body" ] && [ "$body" != "$entry" ] && [ -n "$line" ] && [ "$stops" = "$body $line " ]
then
    echo "PASS: G @pdbtest_add and G @pdbtest.c:44 stop after the function's prologue and at the line ($stops)"
else
    echo "FAIL: G @pdbtest_add and G @pdbtest.c:44 stop after the function's prologue and at the line" \
        "($entry $body $line: $stops)"
    failed=$((failed + 1))
fi

# Once every check has passed, the disks go and the log stays (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m29-debug

exit "$failed"