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
# M29's call stack and expressions in DEBUG, run without a person: DBGEXPR.EXE (C) and DBGEXPRX.EXE (C++), built by
# the SDK with debugging information, call TESTDLL.DLL; DEBUG stops each in testdll_add and shows its stack, frames and
# locals, structures, a class with its base, a template's instance, an array, a string and an enumeration, and sets a
# variable, which the program prints once it goes on.
#
# Usage: tests/lemu/m29-inspect/inspect.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh with an AUTOEXEC.BAT that runs DEBUG on each program with its
# commands from C:\CEXPR.TXT and C:\CXXEXPR.TXT and its output on COM1, then switches off. Prints the log between
# INSP-BEGIN and INSP-END, then a line for each check, and exits with the number that failed.
# Its files are in build/<preset>/lemu/m29-inspect: once every check has passed, only serial.log stays there.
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
work="$state/m29-inspect"
vars="$work/vars.fd"
log="$work/serial.log"

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"
c_commands="$work/cexpr.txt"
cxx_commands="$work/cxxexpr.txt"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null

# The build split the programs' debugging information from them as it staged them: their debug files go where their
# debug package puts them, in \DOS64\SYMBOLS, where DEBUG finds them.
symbols="$root/build/$preset/symbols"
mmd -i "$boot@@1M" ::/DOS64/SYMBOLS 2>/dev/null
mcopy -s -o -i "$boot@@1M" "$symbols/DBGEXPR.EXE" "$symbols/DBGEXPRX.EXE" "$symbols/TESTDLL.DLL" ::/DOS64/SYMBOLS/

# Each program runs to testdll_add, after its prologue; then its stack, frames and expressions, a variable set,
# watchpoints on a variable by @name and on an element, an expression watched at the next stop, and G to the end,
# where the program prints the variable.
printf '%s\r\n' 'G @testdll_add' '.K' '.F 1' '.V' '.P *p' '.P p->colour' '.P p->label' '.F 2' '.V' \
    '.P origin' '.P primes' '.P greeting' '.P primes[2] * 10 + origin.y' '.P (enum colour)6' '.P nosuch' \
    '.P counter = 42' '.WP @counter W 4' '.WP primes[2]' '.WP' '.WPC *' '.W counter' '.W total' '.WL' 'T' '.WC *' \
    'G' 'Q' >"$c_commands"
printf '%s\r\n' 'G @testdll_add' '.K' '.F 1' '.V' '.P *this' '.P width * height' '.P id' '.F 2' \
    '.P s' '.F 3' '.V' '.P r' '.P numbers' '.P numbers.items[1] = 25' '.P shapes::kind::square' 'G' 'Q' \
    >"$cxx_commands"

printf '%s\r\n' 'PATH C:\DOS64' 'ECHO INSP-BEGIN > AUX' 'CD \TESTS' 'ECHO == C > AUX' \
    'DEBUG C:\TESTS\DBGEXPR.EXE < C:\CEXPR.TXT > AUX' 'ECHO EXIT %? > AUX' 'ECHO == C++ > AUX' \
    'DEBUG C:\TESTS\DBGEXPRX.EXE < C:\CXXEXPR.TXT > AUX' 'ECHO EXIT %? > AUX' 'ECHO INSP-END > AUX' 'REBOOT /P' \
    >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT
mcopy -o -i "$boot@@1M" "$c_commands" ::/CEXPR.TXT
mcopy -o -i "$boot@@1M" "$cxx_commands" ::/CXXEXPR.TXT

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-300}" "$qemu" -name m29-inspect -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 "$@"

out="$(tr -d '\r' <"$log")"
sed -n '/INSP-BEGIN/,/INSP-END/p' <<<"$out"

c="$(sed -n '/^== C$/,/^== C++$/p' <<<"$out")"
cxx="$(sed -n '/^== C++$/,/INSP-END/p' <<<"$out")"
failed=0

# A check passes when <pattern> is found at least once in <text>.
check()
{
    if grep -Eq "$3" <<<"$2"; then
        echo "PASS: $1"
    else
        echo "FAIL: $1"
        failed=$((failed + 1))
    fi
}

h='0x[0-9A-F]{16}'
a='[0-9A-F]{16}'

check 'C: .K shows testdll_add in TESTDLL.DLL with its arguments' "$c" \
    "^-?>0  $a  testdll_add\(a=14, b=0\)  .*testdll\.c:38$"
check 'C: then sum_point with its arguments, file and line' "$c" \
    "^ 1  $a  sum_point\(p=$h, scale=2\)  .*dbgexpr\.c:5[0-9]$"
check 'C: then main' "$c" "^ 2  $a  main\(\)  .*dbgexpr\.c:6[0-9]$"
check 'C: then the C library'"'"'s start, by its place in the program' "$c" "^ 3  $a  DBGEXPR\.EXE\+[0-9A-F]+$"
check 'C: .F 1 chooses sum_point' "$c" "^-?>1  $a  sum_point"
check 'C: .V shows its arguments and locals' "$c" '^-?const struct point \*p = 0x[0-9A-F]{16}$'
check 'C: and its local total' "$c" '^int total = 14$'
check 'C: .P shows a structure' "$c" \
    "^-?\(const struct point\) \{x = 3, y = 4, colour = BLUE, label = $h \"local\"\}$"
check 'C: an enumeration by name' "$c" '^-?\(enum colour\) BLUE$'
check 'C: a string' "$c" "^-?\(const char \*\) $h \"local\"$"
check 'C: main'"'"'s locals in frame 2' "$c" \
    "^-?struct point local = \{x = 3, y = 4, colour = BLUE, label = $h \"local\"\}$"
check 'C: a global structure' "$c" "^-?\(struct point\) \{x = 1, y = 2, colour = GREEN, label = $h \"origin\"\}$"
check 'C: an array' "$c" '^-?\(int \[5\]\) \{2, 3, 5, 7, 11\}$'
check 'C: a character array' "$c" '^-?\(char \[6\]\) "hello"$'
check 'C: arithmetic' "$c" '^-?\(int\) 52$'
check 'C: flags of an enumeration' "$c" '^-?\(enum colour\) \(GREEN \| BLUE\)$'
check 'C: an unknown name' "$c" '^-?No symbol "nosuch" in the current context$'
check 'C: a variable set' "$c" '^-?\(int\) 42$'
check 'C: .WP takes @name' "$c" "^-?Watchpoint 0: write of 4 bytes at $a, counter$"
check 'C: and an element of an array, its size its type'"'"'s' "$c" \
    "^-?Watchpoint 1: write of 4 bytes at $a, primes\[2\]$"
check 'C: .WL lists the watched expressions' "$c" '^-?0: counter = \(int\) 42$'
check 'C: and shows them at a stop' "$c" '^1: total = '
check 'C: the program sees the variable set' "$c" '^-*DBGEXPR 14 42$'
check 'C: and ends normally' "$c" 'Program terminated normally \(0\)'

check 'C++: .K shows testdll_add' "$cxx" "^-?>0  $a  testdll_add\(a=6, b=7\)  "
check 'C++: then the method, with this' "$cxx" "^ 1  $a  shapes::rectangle::area\(this=$h\)  .*dbgexprx\.cpp:"
check 'C++: then measure, its argument a reference' "$cxx" "^ 2  $a  measure\(s=\{\.\.\.\}\)  .*dbgexprx\.cpp:"
check 'C++: then main' "$cxx" "^ 3  $a  main\(\)  .*dbgexprx\.cpp:"
check 'C++: .P shows a class with its base and members' "$cxx" "^-?\(const shapes::rectangle\) \{<shapes::shape> = \{\
_vptr\\\$shape = $h, id = 7\}, width = 2, height = 3, form = oblong\}$"
check 'C++: members of this by their names' "$cxx" '^-?\(int\) 6$'
check 'C++: and of its base' "$cxx" '^-?\(int\) 7$'
check 'C++: a reference argument' "$cxx" "^-?\(const shapes::shape &\) \{_vptr\\\$shape = $h, id = 7\}$"
check 'C++: main'"'"'s locals' "$cxx" '^-?shapes::rectangle r = \{<shapes::shape> = '
check 'C++: a template'"'"'s instance' "$cxx" '^-?\(shapes::buffer<long, 3>\) \{items = \{10, 20, 30\}\}$'
check 'C++: an element set' "$cxx" '^-?\(long\) 25$'
check 'C++: a scoped enumerator' "$cxx" '^-?\(shapes::kind\) square$'
check 'C++: the program sees the element set' "$cxx" '^-*DBGEXPRX 13 65$'
check 'C++: and ends normally' "$cxx" 'Program terminated normally \(0\)'

if grep -Eq '^ 4  ' <<<"$c"; then
    echo "FAIL: C: the stack ends at the program's start"
    failed=$((failed + 1))
else
    echo "PASS: C: the stack ends at the program's start"
fi

if grep -Eq 'Exception [0-9A-F]{2}|panic|PANIC|\^ Error' <<<"$out"; then
    echo "FAIL: nothing faults or is refused"
    failed=$((failed + 1))
else
    echo "PASS: nothing faults or is refused"
fi

# Once every check has passed, the disks go and the log stays (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m29-inspect

exit "$failed"