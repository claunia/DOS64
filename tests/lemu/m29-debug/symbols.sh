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
# M29's split debugging information, run without a person: DEBUG finds a shipped program's debug file in the symbol
# tree, \DOS64\SYMBOLS, by the GUID and age of the program's debug directory, and never one of another build.
#
# Usage: tests/lemu/m29-debug/symbols.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh with the build's symbol tree entry of FORMAT.EXE at its place in
# \DOS64\SYMBOLS, as its debug package installs it, and with FORMAT's debug file put under LABEL.EXE's GUID and age as
# LABEL's. AUTOEXEC.BAT runs DEBUG on the shipped FORMAT.EXE and LABEL.EXE, which have no DWARF of their own, with its
# commands from C:\SYMCMDS.TXT and its output to COM1, then switches off. FORMAT's .DLL names the debug file in the
# tree, .SYM finds main and .LINE gives main's file and line; LABEL's debug file is FORMAT's, whose GUID differs, so
# DEBUG passes it over and LABEL has no debugging information. Prints the log between SYM-BEGIN and SYM-END, then a
# line for each check, and exits with the number that failed.
# Its files are in build/<preset>/lemu/m29-symbols: once every check has passed, only serial.log stays there.
#
# Environment:
#   PRESET   build preset whose images and symbol tree to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
build="$root/build/$preset"
state="$build/lemu"
work="$state/m29-symbols"
vars="$work/vars.fd"
log="$work/serial.log"

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"
commands="$work/symcmds.txt"
tree="$work/symbols"

# FORMAT.EXE's entry of the tree as it is, and its debug file again as LABEL.EXE's, under LABEL's GUID and age.
format_key="$(basename "$(find "$build/symbols/FORMAT.EXE" -mindepth 1 -maxdepth 1 -type d | head -1)")"
label_key="$(basename "$(find "$build/symbols/LABEL.EXE" -mindepth 1 -maxdepth 1 -type d | head -1)")"

if [ -z "$format_key" ] || [ -z "$label_key" ]; then
    echo "symbols.sh: build the images of the $preset preset first, which stages the symbol tree" >&2
    exit 1
fi

mkdir -p "$tree/FORMAT.EXE/$format_key" "$tree/LABEL.EXE/$label_key"
cp "$build/symbols/FORMAT.EXE/$format_key/FORMAT.DBG" "$tree/FORMAT.EXE/$format_key/"
cp "$build/symbols/FORMAT.EXE/$format_key/FORMAT.DBG" "$tree/LABEL.EXE/$label_key/LABEL.DBG"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null
mmd -i "$boot@@1M" ::/DOS64/SYMBOLS
mcopy -s -i "$boot@@1M" "$tree/FORMAT.EXE" "$tree/LABEL.EXE" ::/DOS64/SYMBOLS/

printf '%s\r\n' '.DLL' '.SYM main' '.LINE main' 'Q' >"$commands"

printf '%s\r\n' 'PATH C:\DOS64' 'ECHO SYM-BEGIN > AUX' 'ECHO == format > AUX' \
    'DEBUG C:\DOS64\FORMAT.EXE < C:\SYMCMDS.TXT > AUX' 'ECHO == label > AUX' \
    'DEBUG C:\DOS64\LABEL.EXE < C:\SYMCMDS.TXT > AUX' 'ECHO SYM-END > AUX' 'REBOOT /P' >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT
mcopy -o -i "$boot@@1M" "$commands" ::/SYMCMDS.TXT

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-300}" "$qemu" -name m29-dbgsplit -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 "$@"

out="$(tr -d '\r' <"$log")"
sed -n '/SYM-BEGIN/,/SYM-END/p' <<<"$out"

failed=0

# A check passes when <pattern> is found at least <count> times in the part of the log between <from> and <to>.
check()
{
    local found

    found="$(sed -n "/$2/,/$3/p" <<<"$out" | grep -Ec "$5")"

    if [ "$found" -ge "$4" ]; then
        echo "PASS: $1"
    else
        echo "FAIL: $1 ($found of $4)"
        failed=$((failed + 1))
    fi
}

check 'FORMAT.EXE was shipped without DWARF, and its debug file is the tree'"'"'s' '== format' '== label' 1 \
    "C:\\\\DOS64\\\\FORMAT\\.EXE  C:\\\\DOS64\\\\SYMBOLS\\\\FORMAT\\.EXE\\\\$format_key\\\\FORMAT\\.DBG\$"
check '.SYM finds FORMAT'"'"'s main' '== format' '== label' 1 '^-?[0-9A-F]{16}  function  main$'
check '.LINE gives main'"'"'s file and line' '== format' '== label' 1 'main.*format\.c:[0-9]+'
check 'LABEL.EXE'"'"'s debug file of another build is passed over' '== label' 'SYM-END' 1 \
    'C:\\DOS64\\LABEL\.EXE  no debugging information$'
check 'and LABEL has no main' '== label' 'SYM-END' 1 'No symbol'

if grep -Eq 'Exception [0-9A-F]{2}|panic|PANIC' <<<"$out"; then
    echo "FAIL: nothing faults"
    failed=$((failed + 1))
else
    echo "PASS: nothing faults"
fi

# Once every check has passed, the disks go and the log stays (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m29-symbols

exit "$failed"