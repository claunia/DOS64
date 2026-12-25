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
# M29's exit criteria, run without a person: DEBUG on a C and a C++ program that the SDK built with debugging
# information, each calling a DLL, at its prompt and in its full-screen view, with DWARF and then with PDB files.
#
# Usage: tests/lemu/m29-exit/exit.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh with the programs of tests/sdk/dbgexit: EXITC.EXE (C) and
# EXITCXX.EXE (C++) with EXITDLL.DLL, their DWARF split into debug files that go in \DOS64\SYMBOLS, and EXITCP.EXE,
# EXITCXXP.EXE and EXITDLLP.DLL with their PDB files beside them; their sources are in \TESTS too. Its AUTOEXEC.BAT
# runs DEBUG on each program, then switches off:
#
# 1. At the prompt, its commands from a file and its output on COM1, on the four programs. In the C programs: a
#    breakpoint on exitc_measure and one on a line with IF i == 2; G stops at the function, .P *s shows the structure,
#    .S steps into the DLL's exitdll_mix, .K shows the three frames with their arguments, .V the DLL's locals, .O steps
#    back out; G stops at the condition in the loop's third turn, .V shows main's locals, .WP exitc_total watches the
#    global and G stops on its write; .BP exitdll_mix and G stop in the DLL, and G runs the program to its end. In the
#    C++ programs: a breakpoint on figures::box::area, a method written on one line, and one on a line with IF i == 1;
#    G stops at the method, after its prologue, .P *this shows the class with its base, .P width * height its members,
#    .K the frames; .O steps out to mixed, .N to the DLL's call, .S into the DLL, .K, .O back; then the condition, the
#    watchpoint and the breakpoint in the DLL as in C.
# 2. At the keyboard, in the full-screen view (.VIEW), on the four programs again: the breakpoints typed on its command
#    line, F9 to them, F7 into the DLL, Alt+F8 out of it (and, in C++, F8 over a line), the structure and the class
#    shown with .P, the condition (.P i), the watchpoint (.P of the value written) and the breakpoint in the DLL; the
#    screen, read after each key through the kernel's debug monitor on COM1, shows the title bar's file and line, the
#    source, the call stack, the locals and the output. Alt+X brings back the prompt, and Q ends DEBUG.
#
# Prints the log of the prompt's sessions, then a line for each check, and exits with the number that failed. The
# lines are found in the sources by their "L:" marks. Its files are in build/<preset>/lemu/m29-exit: once every check
# has passed, only serial.log and screens.log, the screens read, stay there.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM
#   NAME     the VM's name (default: dos64-m29-exit)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
work="$root/build/$preset/lemu/m29-exit"
vars="$work/vars.fd"
log="$work/serial.log"
screens="$work/screens.log"
sources="$root/tests/sdk/dbgexit"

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

# The build split the DWARF programs' debugging information from them as it staged them: their debug files go where
# their debug package would put them, in \DOS64\SYMBOLS. The PDB files stay beside their programs, in \TESTS.
symbols="$root/build/$preset/symbols"
mmd -i "$boot@@1M" ::/DOS64/SYMBOLS 2>/dev/null
mcopy -s -o -i "$boot@@1M" "$symbols/EXITC.EXE" "$symbols/EXITCXX.EXE" "$symbols/EXITDLL.DLL" ::/DOS64/SYMBOLS/

# The line of a source that ends with the mark L:<name>.
line()
{
    grep -n "// L:$2\$" "$sources/$1" | cut -d: -f1
}

c_mix="$(line exitc.c c-mix)"
c_total="$(line exitc.c c-total)"
c_loop="$(line exitc.c c-loop)"
cxx_area="$(line exitcxx.cpp cxx-area)"
cxx_mixed="$(line exitcxx.cpp cxx-mixed)"
cxx_mix="$(line exitcxx.cpp cxx-mix)"
cxx_total="$(line exitcxx.cpp cxx-total)"
cxx_loop="$(line exitcxx.cpp cxx-loop)"
dll_sum="$(line exitdll.c dll-sum)"

printf '%s\r\n' '.BP exitc_measure' ".BP EXITC.C:$c_total IF i == 2" '.BL' 'G' '.P *s' '.S' '.K' '.V' '.O' '.BC 1' \
    'G' '.V' '.WP exitc_total' '.BC *' 'G' '.WPC *' '.BP exitdll_mix' 'G' '.V' '.BC *' 'G' 'Q' >"$work/c.txt"
printf '%s\r\n' '.BP figures::box::area' ".BP EXITCXX.CPP:$cxx_total IF i == 1" '.BL' 'G' '.P *this' \
    '.P width * height' '.K' '.O' '.N' '.S' '.K' '.O' '.BC 1' 'G' '.V' '.P boxes[1]' '.WP exitcxx_total' '.BC *' 'G' \
    '.WPC *' '.BP exitdll_mix' 'G' '.V' '.BC *' 'G' 'Q' >"$work/cxx.txt"

# The prompt's sessions, then the view's at the keyboard, each announced on COM1.
{
    printf '%s\r\n' 'PATH C:\DOS64' 'CD \TESTS' 'ECHO EXIT-BEGIN > AUX'

    for program in EXITC EXITCXX EXITCP EXITCXXP; do
        commands=C.TXT
        [ "${program#EXITCXX}" != "$program" ] && commands=CXX.TXT
        printf '%s\r\n' "ECHO == $program > AUX" "DEBUG C:\\TESTS\\$program.EXE < C:\\$commands > AUX" \
            'ECHO EXIT %? > AUX'
    done

    printf '%s\r\n' 'ECHO EXIT-END > AUX'

    for program in EXITC EXITCXX EXITCP EXITCXXP; do
        printf '%s\r\n' "ECHO == view $program > AUX" "DEBUG C:\\TESTS\\$program.EXE" "ECHO VIEW-EXIT %? > AUX"
    done

    printf '%s\r\n' 'ECHO VIEW-END > AUX' 'REBOOT /P'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT
mcopy -o -i "$boot@@1M" "$work/c.txt" ::/C.TXT
mcopy -o -i "$boot@@1M" "$work/cxx.txt" ::/CXX.TXT

rm -f "$log" "$screens"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-900}" "$qemu" -name "${NAME:-dos64-m29-exit}" -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" \
    -chardev "socket,id=com1,path=$serial,server=on,wait=off,logfile=$log" -serial chardev:com1 -serial null \
    -device ahci,id=ahci -drive "if=none,id=boot,format=raw,file=$boot" \
    -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -monitor "unix:$monitor,server,nowait" "$@" &
vm=$!

failed=0

# ----- The prompt

# A check passes when <pattern> is found in <text>.
check()
{
    if grep -Eq -- "$3" <<<"$2"; then
        echo "PASS: $1"
    else
        echo "FAIL: $1"
        failed=$((failed + 1))
    fi
}

# Waits until the log has <pattern>, or the VM is gone.
wait_log()
{
    for _ in $(seq 1 1200); do
        grep -q -- "$1" "$log" 2>/dev/null && return 0
        kill -0 "$vm" 2>/dev/null || return 1
        sleep 0.5
    done

    return 1
}

h='0x[0-9A-F]{16}'
a='[0-9A-F]{16}'
dll_at=".*exitdll\\.c:$dll_sum"

# The places where a session stopped, in order, as file:line.
stops()
{
    grep -E "^-*$a  .+  [^ ]+:[0-9]+\$" <<<"$1" | sed -E 's/.*[\\/]//' | tr '\n' ' '
}

# Checks the stops of a session against the regular expression <expected>.
check_stops()
{
    local found

    found="$(stops "$2")"

    if [[ "$found" =~ ^$3$ ]]; then
        echo "PASS: $1"
    else
        echo "FAIL: $1"
        echo "      found:    $found"
        echo "      expected: $3"
        failed=$((failed + 1))
    fi
}

# The C program's session, <name> its program.
check_c()
{
    local name="$1" s

    s="$(sed -n "/^== $name\$/,/^-*EXIT [0-9]/p" <<<"$out")"

    check "$name: a breakpoint on a function" "$s" \
        "^-*Breakpoint 1 at $a  exitc_measure\\+[0-9A-F]+  .*exitc\\.c:$c_mix\$"
    check "$name: a breakpoint on a line, with a condition" "$s" \
        "^-*Breakpoint 2 at $a  main\\+[0-9A-F]+  .*exitc\\.c:$c_total\$"
    check "$name: G stops at the function" "$s" '^-*Breakpoint 1, hit 1$'
    check "$name: and shows its line" "$s" "^ +$c_mix  +int mixed = exitdll_mix\\(s->index, s->value\\);"
    check "$name: .P shows the structure" "$s" \
        "^-*\\(const struct sample\\) \\{index = 0, value = 10, shade = DARK, label = $h \"sample\"\\}\$"
    check "$name: .S steps into the DLL" "$s" "^-*$a  exitdll_mix\\+[0-9A-F]+  .*exitdll\\.c:$dll_sum\$"
    check "$name: .K shows the DLL's function with its arguments" "$s" \
        "^-*>0  $a  exitdll_mix\\(a=0, b=10\\)  .*exitdll\\.c:$dll_sum\$"
    check "$name: then the function that called it" "$s" "^ 1  $a  exitc_measure\\(s=$h\\)  .*exitc\\.c:$c_mix\$"
    check "$name: then main" "$s" "^ 2  $a  main\\(\\)  .*exitc\\.c:"
    check "$name: .V shows the DLL's arguments" "$s" '^-*int a = 0$'
    check "$name: the condition stops in the third turn" "$s" '^-*Breakpoint 2, hit 1$'
    check "$name: where .V shows main's locals" "$s" '^int i = 2$'
    check "$name: and its structure" "$s" \
        "^-*struct sample s = \\{index = 2, value = 10, shade = DARK, label = $h \"sample\"\\}\$"
    check "$name: a watchpoint on the global" "$s" "^-*Watchpoint 0: write of 4 bytes at $a, exitc_total\$"
    check "$name: stops on its write" "$s" "^-*Watchpoint 0 \\(write at $a\\) exitc_total\$"
    check "$name: a breakpoint in the DLL" "$s" "^-*Breakpoint [0-9]+ at $a  exitdll_mix\\+[0-9A-F]+  $dll_at\$"
    check "$name: stops there in the fourth turn" "$s" '^-*int a = 3$'
    check "$name: the program ends" "$s" '^-*EXITC 125 125$'
    check "$name: normally" "$s" 'Program terminated normally \(0\)'
    check "$name: and DEBUG with it" "$s" '^-*EXIT 0$'

    # The function, .S into the DLL, .O back, the condition, the watchpoint, the DLL.
    local x='exitc\.c' d="exitdll\\.c:$dll_sum"
    check_stops "$name: the stops are at the lines expected" "$s" \
        "$x:$c_mix $d $x:$c_mix $x:$c_total $x:$c_loop $d "
}

# The C++ program's session.
check_cxx()
{
    local name="$1" s base="\\{<figures::figure> = \\{_vptr\\\$figure = $h"

    s="$(sed -n "/^== $name\$/,/^-*EXIT [0-9]/p" <<<"$out")"

    check "$name: a breakpoint on a method on one line" "$s" \
        "^-*Breakpoint 1 at $a  figures::box::area.*\\+[0-9A-F]+  .*exitcxx\\.cpp:$cxx_area\$"
    check "$name: a breakpoint on a line, with a condition" "$s" \
        "^-*Breakpoint 2 at $a  main\\+[0-9A-F]+  .*exitcxx\\.cpp:$cxx_total\$"
    check "$name: G stops at the method" "$s" '^-*Breakpoint 1, hit 1$'
    check "$name: after its prologue" "$s" \
        "^-*$a  figures::box::area.*\\+[1-9A-F][0-9A-F]*  .*exitcxx\\.cpp:$cxx_area\$"
    check "$name: .P shows the class with its base" "$s" \
        "^-*\\(const figures::box\\) $base, id = 1\\}, width = 2, height = 3\\}\$"
    check "$name: and its members by their names" "$s" '^-*\(int\) 6$'
    check "$name: .K shows the method with this" "$s" \
        "^-*>0  $a  figures::box::area\\(this=$h\\)  .*exitcxx\\.cpp:$cxx_area\$"
    check "$name: then the method that called it" "$s" \
        "^ 1  $a  figures::box::mixed\\(this=$h\\)  .*exitcxx\\.cpp:$cxx_mixed\$"
    check "$name: then main" "$s" "^ 2  $a  main\\(\\)  .*exitcxx\\.cpp:"
    check "$name: .S steps into the DLL" "$s" "^-*>0  $a  exitdll_mix\\(a=6, b=1\\)  .*exitdll\\.c:$dll_sum\$"
    check "$name: called by mixed" "$s" "^ 1  $a  figures::box::mixed\\(this=$h\\)  .*exitcxx\\.cpp:$cxx_mix\$"
    check "$name: the condition stops in the second turn" "$s" '^-*Breakpoint 2, hit 1$'
    check "$name: where .V shows main's locals" "$s" '^int i = 1$'
    check "$name: and an element of its array of classes" "$s" \
        "^-*\\(figures::box\\) $base, id = 2\\}, width = 3, height = 4\\}\$"
    check "$name: a watchpoint on the global" "$s" "^-*Watchpoint 0: write of 4 bytes at $a, exitcxx_total\$"
    check "$name: stops on its write" "$s" "^-*Watchpoint 0 \\(write at $a\\) exitcxx_total\$"
    check "$name: a breakpoint in the DLL" "$s" "^-*Breakpoint [0-9]+ at $a  exitdll_mix\\+[0-9A-F]+  $dll_at\$"
    check "$name: stops there in the third turn" "$s" '^-*int a = 20$'
    check "$name: the program ends" "$s" '^-*EXITCXX 88 88$'
    check "$name: normally" "$s" 'Program terminated normally \(0\)'
    check "$name: and DEBUG with it" "$s" '^-*EXIT 0$'

    # The method, .O out, .N, .S into the DLL, .O back, the condition, the watchpoint, the DLL.
    local x='exitcxx\.cpp' d="exitdll\\.c:$dll_sum"
    check_stops "$name: the stops are at the lines expected" "$s" \
        "$x:$cxx_area $x:$cxx_mixed $x:$cxx_mix $d $x:$cxx_mix $x:$cxx_total $x:$cxx_loop $d "
}

# ----- The view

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
            '*') k=shift-8 ;;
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

# The view on the C program <name>.
view_c()
{
    local name="$1"

    expect "view $name: DEBUG waits at its prompt" '^-$'
    type_line '.VIEW'
    expect "view $name: .VIEW shows the view" "DEBUG  $name\\.EXE" ' Call stack ' ' Locals ' ' Output '

    type_line '.BP exitc_measure'
    expect "view $name: a breakpoint on the function" 'Breakpoint 1 at '
    type_line ".BP EXITC.C:$c_total IF i == 2"
    expect "view $name: and one on a line, with a condition" 'Breakpoint 2 at '

    keys f9
    expect "view $name: F9 stops at the function" "EXITC\\.C:$c_mix *\$" \
        "$c_mix +int mixed = exitdll_mix\\(s->index, s->value\\);" 'exitc_measure\(s=0x' 'main\(\)'

    type_line '.P *s'
    expect "view $name: .P shows the structure" 'sample\) \{index = 0, value = 10, shade = DA'

    keys f7
    expect "view $name: F7 steps into the DLL" "EXITDLL\\.C:$dll_sum *\$" 'exitdll_mix\(a=0, b=10\)' \
        'exitc_measure\(s=0x' 'int sum = '

    keys alt-f8
    expect "view $name: Alt+F8 steps out of it" "EXITC\\.C:$c_mix *\$" '^-\.O'

    type_line '.BC 1'
    keys f9
    expect "view $name: F9 stops at the condition" "EXITC\\.C:$c_total *\$"
    type_line '.P i'
    expect "view $name: in the loop's third turn" '^\(int\) 2  '

    # The global written in the third turn: 69, and the program stopped after the write, at the loop's next line.
    type_line '.WP exitc_total'
    keys f9
    expect "view $name: F9 stops on the watchpoint" "EXITC\\.C:$c_loop *\$"
    type_line '.P exitc_total'
    expect "view $name: after the write" '^\(volatile int\) 69  '

    type_line '.WPC *'
    type_line '.BC *'
    type_line '.BP exitdll_mix'
    keys f9
    expect "view $name: F9 stops at the breakpoint in the DLL" "EXITDLL\\.C:$dll_sum *\$" 'exitdll_mix\(a=3, b=10\)'

    type_line '.BC *'
    keys f9
    expect "view $name: F9 runs the program to its end" 'Program terminated normally \(0\)'

    keys alt-x
    expect "view $name: Alt+X leaves the view for the prompt" '^-$'
    type_line 'Q'
}

# The view on the C++ program <name>.
view_cxx()
{
    local name="$1"

    expect "view $name: DEBUG waits at its prompt" '^-$'
    type_line '.VIEW'
    expect "view $name: .VIEW shows the view" "DEBUG  $name\\.EXE" ' Call stack ' ' Locals ' ' Output '

    type_line '.BP figures::box::area'
    expect "view $name: a breakpoint on the method" 'Breakpoint 1 at '
    type_line ".BP EXITCXX.CPP:$cxx_total IF i == 1"
    expect "view $name: and one on a line, with a condition" 'Breakpoint 2 at '

    keys f9
    expect "view $name: F9 stops at the method" "EXITCXX\\.CPP:$cxx_area *\$" 'figures::box::area\(this=' \
        'figures::box::mixed\(this' 'main\(\)'

    type_line '.P *this'
    expect "view $name: .P shows the class" 'id = 1\}, width = 2, height = 3'

    keys alt-f8
    expect "view $name: Alt+F8 steps out to the caller" "EXITCXX\\.CPP:$cxx_mixed *\$"

    keys f8
    expect "view $name: F8 steps over the line" "EXITCXX\\.CPP:$cxx_mix *\$"

    keys f7
    expect "view $name: F7 steps into the DLL" "EXITDLL\\.C:$dll_sum *\$" 'exitdll_mix\(a=6, b=1\)'

    keys alt-f8
    expect "view $name: Alt+F8 steps out of it" "EXITCXX\\.CPP:$cxx_mix *\$"

    type_line '.BC 1'
    keys f9
    expect "view $name: F9 stops at the condition" "EXITCXX\\.CPP:$cxx_total *\$"
    type_line '.P i'
    expect "view $name: in the loop's second turn" '^\(int\) 1  '

    # The global written in the second turn: 42, and the program stopped after the write, at the loop's next line.
    type_line '.WP exitcxx_total'
    keys f9
    expect "view $name: F9 stops on the watchpoint" "EXITCXX\\.CPP:$cxx_loop *\$"
    type_line '.P exitcxx_total'
    expect "view $name: after the write" '^\(volatile int\) 42  '

    type_line '.WPC *'
    type_line '.BC *'
    type_line '.BP exitdll_mix'
    keys f9
    expect "view $name: F9 stops at the breakpoint in the DLL" "EXITDLL\\.C:$dll_sum *\$" 'exitdll_mix\(a=20, b=3\)'

    type_line '.BC *'
    keys f9
    expect "view $name: F9 runs the program to its end" 'Program terminated normally \(0\)'

    keys alt-x
    expect "view $name: Alt+X leaves the view for the prompt" '^-$'
    type_line 'Q'
}

if wait_log 'EXIT-END'; then
    out="$(tr -d '\r' <"$log")"
    sed -n '/EXIT-BEGIN/,/EXIT-END/p' <<<"$out"

    check_c EXITC
    check_cxx EXITCXX
    check_c EXITCP
    check_cxx EXITCXXP
else
    echo "FAIL: the sessions at the prompt end"
    failed=$((failed + 1))
fi

for program in EXITC EXITCXX EXITCP EXITCXXP; do
    if wait_log "== view $program"; then
        case "$program" in
            EXITCXX*) view_cxx "$program" ;;
            *) view_c "$program" ;;
        esac
    fi
done

wait "$vm"

out="$(tr -d '\r' <"$log")"

if [ "$(grep -c 'VIEW-EXIT 0' <<<"$out")" -eq 4 ]; then
    echo "PASS: DEBUG ends after each view"
else
    echo "FAIL: DEBUG ends after each view"
    failed=$((failed + 1))
fi

if grep -Eq 'Exception [0-9A-F]{2}|panic|PANIC|\^ Error' <<<"$out"; then
    echo "FAIL: nothing faults, no command is refused"
    failed=$((failed + 1))
else
    echo "PASS: nothing faults, no command is refused"
fi

# Once every check has passed, the disks go and the logs stay (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m29-exit

exit "$failed"