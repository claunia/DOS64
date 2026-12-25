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
# The display's refresh rate, DOS64_SYS_VIDEO_REFRESH, and WAIT_RETRACE timed against it, on QEMU's display adapters,
# run without a person.
#
# Usage: tests/lemu/m33-refresh/refresh.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh whose AUTOEXEC.BAT runs \TESTS\REFRESH.EXE and switches off,
# once on each of QEMU's standard VGA (-vga std), its bochs-display and its virtio-vga, which OVMF's video drivers
# give a GOP. REFRESH asks the rate in text mode, mode 13h, mode 12h and the native mode, waits for the retrace for
# five seconds in each, and gives the frames a second it measured on COM1. OVMF gives no EDID, so the rate is 60 Hz,
# assumed, and the frames have to come within 1% of it; the kernel's log has to say the same.
#
# Prints REFRESH's lines and a line for each check, and exits with the number that failed. Its files are in
# build/<preset>/lemu/m33-refresh: once every check has passed, only the serial logs stay there.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM
#   NAME     the VMs' names' start (default: m33-refresh)
#   ADAPTERS the adapters to try (default: "std bochs virtio")

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
work="$root/build/$preset/lemu/m33-refresh"
boot="$work/boot.img"

rm -rf "$work"
mkdir -p "$work"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null || exit 1
printf '%s\r\n' 'PATH C:\DOS64' 'ECHO M33-REFRESH > AUX' 'C:\TESTS\REFRESH' 'ECHO M33-REFRESH-END %? > AUX' \
    'REBOOT /P' >"$work/autoexec.bat"
mcopy -o -i "$boot@@1M" "$work/autoexec.bat" ::/AUTOEXEC.BAT

failed=0

pass()
{
    echo "PASS: $1"
}

fail()
{
    echo "FAIL: $1"
    failed=$((failed + 1))
}

for adapter in ${ADAPTERS:-std bochs virtio}; do
    case "$adapter" in
        std) display=(-vga std) ;;
        bochs) display=(-vga none -device bochs-display) ;;
        virtio) display=(-vga none -device virtio-vga) ;;
        *)
            fail "$adapter: no such adapter"
            continue
            ;;
    esac

    log="$work/serial-$adapter.log"
    vars="$work/vars-$adapter.fd"
    cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

    # shellcheck disable=SC2086
    timeout "${TIMEOUT:-600}" "$qemu" -name "${NAME:-m33-refresh}-$adapter" -machine q35 $accel -m 512 \
        -display none "${display[@]}" \
        -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
        -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" \
        -device ahci,id=ahci -drive "if=none,id=boot,format=raw,file=$boot,snapshot=on" \
        -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 "$@"

    text="$(tr -d '\r' <"$log")"

    grep '^REFRESH ' <<<"$text" | sed "s/^/$adapter: /"

    if grep -q 'refresh rate 60.000 Hz, assumed' <<<"$text"; then
        pass "$adapter: the kernel assumes 60 Hz without an EDID"
    else
        fail "$adapter: the kernel's log has no assumed rate"
    fi

    for mode in text 13h 12h native; do
        line="$(grep "^REFRESH $mode: " <<<"$text")"

        if grep -q 'rate 60000 mHz assumed' <<<"$line"; then
            pass "$adapter: $mode: the rate is 60000 mHz, assumed"
        else
            fail "$adapter: $mode: the rate is not 60000 mHz, assumed"
        fi

        # Within 1% of 60 Hz: 59400 to 60600 mHz.
        measured="$(sed -n 's/.* us = \([0-9]*\) mHz.*/\1/p' <<<"$line")"

        if [ -n "$measured" ] && [ "$measured" -ge 59400 ] && [ "$measured" -le 60600 ]; then
            pass "$adapter: $mode: WAIT_RETRACE paced $measured mHz"
        else
            fail "$adapter: $mode: WAIT_RETRACE paced ${measured:-nothing}"
        fi
    done

    if grep -q 'REFRESH: all passed' <<<"$text" && grep -q 'M33-REFRESH-END 0' <<<"$text"; then
        pass "$adapter: REFRESH passed"
    else
        fail "$adapter: REFRESH failed"
    fi
done

[ "$failed" -eq 0 ] && PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m33-refresh/boot.img 'm33-refresh/vars-*.fd'

exit "$failed"