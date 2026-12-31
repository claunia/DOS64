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
#
# M33's whole set of samples, run without a person: every sample built at once in \DEV\SAMPLES on DOS64, with MAKE and
# with NINJA, then each section's scenario, which builds its samples again and runs each, checking its output or its
# screen.
#
# Usage: tests/lemu/m33-samples/all.sh
#
# First, on the host, every directory of sdk/samples must have an output in the MAKEFILE's all and in build.ninja's
# all. Then it boots a FAT disk made by tests/lemu/vms/make-disk.sh whose AUTOEXEC.BAT, in \DEV\SAMPLES after
# DEVVARS, runs MAKE CLEAN, MAKE (every output built), MAKE again (nothing to do), NINJA -t clean, NINJA (every output
# built) and NINJA again (no work to do), each output looked for after each build, and switches off; the log must
# hold no warning and no error. Last, it runs progs.sh, console.sh, video.sh, sound.sh, netdrv.sh and games.sh in turn.
# Prints a line for each check and each section, and exits with the number that failed. Its files are in
# build/<preset>/lemu/m33-all: once every check has passed, only serial.log stays there.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: qemu-system-x86_64; LEMU's works too)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM
#   TIMEOUT  seconds the build may take (default: 3600)
#   SECTIONS the sections' scenarios to run (default: progs console video sound netdrv games; empty for none)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-qemu-system-x86_64}"
accel="${ACCEL:--accel kvm -cpu host}"
samples="$root/sdk/samples"
work="$root/build/$preset/lemu/m33-all"
vars="$work/vars.fd"
log="$work/serial.log"
boot="$work/boot.img"
batch="$work/autoexec.bat"
failed=0

check()
{
    if [ "$1" = 0 ]; then
        echo "PASS: $2"
    else
        echo "FAIL: $2"
        failed=$((failed + 1))
    fi
}

# The outputs of the MAKEFILE's all: its PROGRAMS and OTHERS, their lines joined.
outputs=($(sed -e ':a' -e '/\\$/N; s/\\\n//; ta' "$samples/MAKEFILE" |
    sed -n -E 's/^(PROGRAMS|OTHERS) *\+?= *//p' | tr -s ' ' '\n' | grep -v '^$'))

# Every sample's directory has an output in the MAKEFILE and in build.ninja's all.
ninja_all="$(sed -e ':a' -e '/\$$/N; s/\$\n//; ta' "$samples/build.ninja" | sed -n 's/^build all: phony //p')"
missing=0
for dir in "$samples"/*/; do
    name="$(basename "$dir")"
    printf '%s\n' "${outputs[@]}" |
        grep "^$name/" >/dev/null || { echo "  $name has no output in the MAKEFILE"; missing=1; }
    grep -q "\b$name/" <<<"$ninja_all" || { echo "  $name has no output in build.ninja's all"; missing=1; }
done
check "$missing" "every sample is in the MAKEFILE and in build.ninja (${#outputs[@]} outputs)"

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

if [ ! -d "$root/build/$preset/stage-live/DEV/BIN" ]; then
    echo "all.sh: the build has no \\DEV\\BIN: configure it with DOS64_BUILD_LLVM" >&2
    exit 1
fi

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" --size 2048 >/dev/null || exit 1

# Each output, in DOS's spelling, looked for after a build.
look()
{
    for output in "${outputs[@]}"; do
        local dos="${output//\//\\}"
        printf 'IF EXIST %s ECHO %s %s > AUX\r\n' "${dos^^}" "$1" "$output"
    done
}

{
    printf '%s\r\n' 'PATH C:\DOS64' 'ECHO ALL-BEGIN > AUX' 'CALL C:\DEV\DEVVARS' 'CD \DEV\SAMPLES' \
        'ECHO == make > AUX' 'MAKE CLEAN >& AUX' 'MAKE >& AUX' 'ECHO MAKE-EXIT %? > AUX'
    look MADE
    printf '%s\r\n' 'ECHO == make again > AUX' 'MAKE >& AUX' 'ECHO == ninja > AUX' 'NINJA -t clean >& AUX' \
        'NINJA >& AUX' 'ECHO NINJA-EXIT %? > AUX'
    look NINJAED
    printf '%s\r\n' 'ECHO == ninja again > AUX' 'NINJA >& AUX' 'ECHO ALL-END > AUX' 'REBOOT /P'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

# shellcheck disable=SC2086
timeout "${TIMEOUT:-3600}" "$qemu" -name dos64-m33-all -machine q35 $accel -m 1024 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0

text="$(tr -d '\r' <"$log" | sed -n '/^ALL-BEGIN/,/^ALL-END/p')"
section() { sed -n "/^== $1\$/,/^== /p" <<<"$text"; }

grep -q '^ALL-END' <<<"$text"
check $? "the batch ran to its end"
grep -q '^MAKE-EXIT 0' <<<"$text"
check $? "MAKE builds every sample"
[ "$(grep -c '^MADE ' <<<"$text")" = "${#outputs[@]}" ]
check $? "MAKE made all ${#outputs[@]} outputs ($(grep -c '^MADE ' <<<"$text"))"
section 'make again' | grep -iE 'up to date|nothing to be done' >/dev/null
check $? "MAKE finds nothing to do the second time"
! section 'make again' | grep -E '(clang|lld-link|nasm) ' >/dev/null
check $? "MAKE runs no tool the second time"
grep -q '^NINJA-EXIT 0' <<<"$text"
check $? "NINJA builds every sample"
[ "$(grep -c '^NINJAED ' <<<"$text")" = "${#outputs[@]}" ]
check $? "NINJA made all ${#outputs[@]} outputs ($(grep -c '^NINJAED ' <<<"$text"))"
section 'ninja again' | grep 'no work to do' >/dev/null
check $? "NINJA has no work to do the second time"
! grep -qiE '(warning|error):' <<<"$text"
check $? "no warning and no error"

if [ "$failed" = 0 ]; then
    rm -f "$boot" "$vars" "$batch"
else
    grep -iE '(warning|error):' <<<"$text" | head -20
fi

# Each section's scenario, which runs its samples.
for name in ${SECTIONS-progs console video sound netdrv games}; do
    "$root/tests/lemu/m33-samples/$name.sh" >"$work/$name.log" 2>&1
    status=$?
    check "$status" "$name.sh (its log in $work/$name.log)"
done

exit "$failed"