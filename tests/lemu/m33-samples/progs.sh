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
# The check of the SDK samples of "Programs, files and the system": ARGS, CHILD, CTRLC, FILELIST, TREE, FILEIO, DRIVES,
# COUNTRY, SYSCONF, DLL, SIEVE, ALARM and BIGCLOCK, each built in \DEV\SAMPLES with MAKE, then run, then built again
# with NINJA, on DOS64.
#
# Usage: tests/lemu/m33-samples/progs.sh
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh, with \DEV's tools from DEV, an empty CD-ROM drive, E:,
# for CTRLC's critical error, and a USB flash drive for DRIVES /E to eject. AUTOEXEC.BAT deletes the samples' programs,
# builds them with MAKE, runs each with its output sent to COM1, deletes them again, builds them with NINJA, runs DLL
# again and switches off. The host sends the interactive samples their keys through QEMU's monitor as their output asks
# for them (Ctrl+C, Ctrl+Break and Esc to CTRLC, the arrows and Enter to TREE, a key to ALARM and BIGCLOCK), takes
# screenshots of TREE, ALARM and BIGCLOCK, then checks the log. Prints PASS or FAIL and returns 0 or 1. After a pass the
# disks in build/<preset>/lemu are deleted; the serial log, m33-progs.log, and the screenshots, m33-progs-*.png, stay.
#
# Environment: PRESET (default uefi-debug); QEMU, LEMU's qemu-system-x86_64 (default
# ~/Development/lemu/build-x86_64/qemu-system-x86_64); ACCEL (default -accel tcg, as KVM fails while VMware's vmmon
# is loaded; -accel kvm -cpu host otherwise); BUILD, another build directory whose staged \DEV, with the on-target
# clang in BIN, serves a build configured without it, or DEV, that \DEV itself (default: the preset's own
# stage-live/DEV); TIMEOUT in seconds (default 14400).

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
accel="${ACCEL:--accel tcg}"
state="$root/build/$preset/lemu"
dev="${DEV:-${BUILD:-$root/build/$preset}/stage-live/DEV}"
name="m33-progs"
boot="$state/$name.img"
stick="$state/$name-stick.img"
vars="$state/$name-vars.fd"
log="$state/$name.log"
monitor="$state/$name.mon"

if [ ! -e "$dev/BIN/CLANG.EXE" ]; then
    echo "progs.sh: $dev/BIN has no CLANG.EXE: build with DOS64_BUILD_LLVM, or name another \\DEV in DEV" >&2
    exit 2
fi

mkdir -p "$state"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" --size 2048 >/dev/null || exit 1

# \DEV's tools, headers and libraries, when the build has none of its own; its samples stay the build's.
for part in BIN INCLUDE LIB SHARE DEVVARS.BAT; do
    mcopy -s -o -Q -i "$boot@@1M" "$dev/$part" ::/DEV/ || exit 1
done

# The USB flash drive, 16 MiB of FAT.
rm -f "$stick"
truncate -s 16M "$stick"
mformat -i "$stick" -v STICK ::
printf 'on the stick\r\n' >"$state/$name-stick.txt"
mcopy -i "$stick" "$state/$name-stick.txt" ::/STICK.TXT

# The samples of this section, as MAKE and NINJA name them.
programs="args/args.exe child/child.exe ctrlc/ctrlc.exe filelist/filelist.exe tree/tree.exe fileio/fileio.exe"
programs="$programs drives/drives.exe country/country.exe sysconf/sysconf.exe dll/dll.exe sieve/sieve.exe"
programs="$programs alarm/alarm.exe bigclock/bigclock.exe"
deletes=()

for program in $programs dll/dlldemo.dll dll/dlldemo.lib; do
    deletes+=("IF EXIST ${program//\//\\} DEL ${program//\//\\} > NUL")
done

printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'CALL C:\DEV\DEVVARS' 'CD \DEV\SAMPLES' 'ECHO PROGS-BEGIN > AUX' \
    "${deletes[@]}" "MAKE $programs >& AUX" 'ECHO PROGS-MADE > AUX' \
    'CD ARGS' 'ARGS one "two words" *.C /X > AUX' 'CD ..' \
    'CHILD\CHILD > AUX' \
    'ECHO PROGS-CTRLC1 > AUX' 'CTRLC\CTRLC E: > AUX' 'ECHO PROGS-CTRLC2 > AUX' 'CTRLC\CTRLC > AUX' \
    'IF ERRORLEVEL 3 ECHO PROGS-CTRLC-EXIT-3 > AUX' \
    'FILELIST\FILELIST DLL > AUX' \
    'ECHO PROGS-TREE > AUX' 'CD TREE' 'TREE.EXE C:\DEV > AUX' 'CD ..' \
    'FILEIO\FILEIO > AUX' \
    'CD COUNTRY' 'COUNTRY.EXE > AUX' 'COUNTRY.EXE 49 > AUX' 'CD ..' \
    'SYSCONF\SYSCONF > AUX' \
    'DLL\DLL > AUX' \
    'SIEVE\SIEVE 8191 1000 > AUX' \
    'ALARM\ALARM +3 Time to test the alarm > AUX' \
    'ECHO PROGS-BIGCLOCK > AUX' 'BIGCLOCK\BIGCLOCK' 'ECHO PROGS-BIGCLOCK-END > AUX' \
    'DRIVES\DRIVES > AUX' 'FOR %%D IN (D E F G H) DO DRIVES\DRIVES /E %%D: > AUX' 'ECHO PROGS-EJECTED > AUX' \
    'DRIVES\DRIVES > AUX' \
    "${deletes[@]}" "NINJA $programs >& AUX" 'ECHO PROGS-NINJA > AUX' 'DLL\DLL > AUX' \
    'ECHO PROGS-END > AUX' 'REBOOT /P' >"$state/$name-autoexec.bat"
mcopy -o -i "$boot@@1M" "$state/$name-autoexec.bat" ::/AUTOEXEC.BAT
rm -f "$log" "$state/$name"-*.png

# shellcheck disable=SC2086
timeout "${TIMEOUT:-14400}" "$qemu" -name "dos64-$name" -machine q35 $accel -m 2048 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null \
    -monitor "unix:$monitor,server,nowait" -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -device ide-cd,bus=ahci.1 -device qemu-xhci,id=xhci \
    -drive "if=none,id=stick,format=raw,file=$stick" -device usb-storage,bus=xhci.0,drive=stick,removable=on &
vm=$!
trap 'kill "$vm" 2>/dev/null' EXIT

# Waits until the log has @p text past what an earlier wait took, or the VM ends.
seen=0
wait_for() {
    while kill -0 "$vm" 2>/dev/null; do
        if tail -c +$((seen + 1)) "$log" 2>/dev/null | grep -a -- "$1" >/dev/null; then
            seen=$(grep -abo -- "$1" "$log" | tail -1 | cut -d: -f1)
            return 0
        fi
        sleep 1
    done
    return 1
}

monitor() { printf '%s\n' "$1" | socat - "UNIX-CONNECT:$monitor" >/dev/null 2>&1; }
# Presses @p key until the log shows @p text, at most five times.
press_until() {
    for _ in 1 2 3 4 5; do
        key "$1" 8
        tail -c +$((seen + 1)) "$log" | grep -a -- "$2" >/dev/null && return 0
    done
    return 1
}
key() {
    monitor "sendkey $1"
    sleep "${2:-2}"
}
screenshot() {
    monitor "screendump $state/$name-$1.ppm"
    sleep 2
    magick "$state/$name-$1.ppm" "$state/$name-$1.png" 2>/dev/null && rm -f "$state/$name-$1.ppm"
}

# CTRLC, first run: two breaks ignored, then Esc. Second run: Ctrl+C, Ctrl+Break and Ctrl+C, the third ending it.
wait_for PROGS-CTRLC1 && wait_for "Esc ends it" && key ctrl-c 5 && key ctrl-c 5 && press_until esc "Esc: returning"
wait_for PROGS-CTRLC2 && wait_for "Esc ends it" && key ctrl-c 5 && key ctrl-pause 5 && key ctrl-c 5

# TREE in C:\DEV: down to INCLUDE, opened, down to its first directory, chosen.
if wait_for PROGS-TREE; then
    sleep 20
    key down
    key down
    key right 4
    key down 4
    screenshot tree
    key ret
fi

# ALARM rings three seconds after it starts: its box, then a key.
wait_for "Alarm at" && sleep 3 && screenshot alarm && key spc
wait_for PROGS-BIGCLOCK && sleep 20 && screenshot bigclock && key spc

wait "$vm"
trap - EXIT

result=PASS

fail() {
    [ "$result" = PASS ] && result="FAIL ($1)"
}

has() { grep -aq -- "$1" "$log" || fail "$2"; }

made="$(sed -n '/PROGS-BEGIN/,/PROGS-MADE/p' "$log")"
built="$(sed -n '/PROGS-EJECTED/,/PROGS-NINJA/p' "$log")"

for program in $programs dll/dlldemo.dll; do
    grep -q "o $program" <<<"$made" || fail "MAKE did not build $program"
    grep -q "LINK $program" <<<"$built" || fail "NINJA did not build $program"
done

has 'argv\[2\] = \[two words\]' ARGS
has '\[ARGS.C\]' "ARGS's wildcard"
has 'GREETING=Hello from CHILD' "CHILD's environment"
has 'CHILD /UPPER ended normally, with exit code 7' "CHILD's exit code"
has 'THE SECOND LINE' "CHILD's standard input and output"
has 'copied 3 lines' "CHILD's standard error"
has 'Not ready reading drive E' "CTRLC's critical error"
has 'answered Retry 2 times, then Fail' "CTRLC's answers"
has 'Break 2 caught and ignored' "CTRLC's breaks"
has 'atexit: 2 breaks caught, goodbye' "CTRLC's atexit after main"
has 'The third: ending with exit(3)' "CTRLC's Ctrl+Break"
has 'atexit: 3 breaks caught, goodbye' "CTRLC's atexit after exit"
has PROGS-CTRLC-EXIT-3 "CTRLC's exit code"
has 'Directory of C:\\DEV\\SAMPLES\\DLL' FILELIST
has 'DLLDEMO.DEF' "FILELIST's short names"
has '^C:\\DEV\\INCLUDE\\' "TREE's choice"
has 'Child: reading the locked bytes gives error 33' "FILEIO's lock"
has 'Child: opening it to write gives error 32' "FILEIO's sharing mode"
has 'Child: opening it to read gives a handle of its own' "FILEIO's child"
has "it is now at 163, the file's end" "FILEIO's shared position"
has 'Deleted it, and its directory' FILEIO
has 'Long names' DRIVES
has 'was removed safely' "DRIVES /E"
has 'Country 1, code page' COUNTRY
has 'Country 49, code page' "COUNTRY 49"
has 'Sorted by country:' "COUNTRY's sorting"
has 'Processor: ' SYSCONF
has 'CONFIG.SYS: FILES=' "SYSCONF's CONFIG.SYS"
has "DLLDEMO: told of the program's start" "DLL's entry point"
has 'DLL: DLLDEMO.DLL is loaded' "DLL's module"
has 'the function of ordinal 2 gives 42' "DLL's ordinal"
has 'the program.s total, which the DLL added to, is 35' "DLL's shared data"
has "DLLDEMO: told of the program's end, after 100 calls" "DLL's end"
has 'primes below 8191, found 1000 times' SIEVE
has 'Time to test the alarm' ALARM
has PROGS-BIGCLOCK-END BIGCLOCK
has PROGS-END "the batch did not end"
[ "$(sed -n '/PROGS-NINJA/,/PROGS-END/p' "$log" | grep -ac 'after 100 calls')" -eq 1 ] || fail "DLL built by NINJA"
echo "$result"
[ "$result" = PASS ] || exit 1

PRESET="$preset" "$root/tests/lemu/vms/clean.sh" "$name.img" "$name-stick.img" "$name-vars.fd" "$name-stick.txt" \
    "$name-autoexec.bat" "$name.mon"