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
# M27's joystick test, run without a person: JOYSTICK, the joystick system calls and the VDM's game port, with no
# joystick or with a USB gamepad of the host's passed through.
#
# Usage: tests/lemu/m27-usb/joystick.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh with a JOYSTICK.INI of 17 devices' calibrations in \DOS64 and an
# AUTOEXEC.BAT that writes what it does to COM1 and switches off: JOYSTICK, JOYSTICK 1, JOYSTICK /LOAD, which sets 16
# calibrations and is refused the 17th, and \TESTS\JOYPORT, which reads port 201h and INT 15h AH=84h in the VDM
# (into C:\JOYPORT.TXT, which TYPE shows, as the VDM does not take the shell's redirection of a DOS program's output).
# Without JOY_USB, there is no joystick: JOYSTICK finds none, the port's axes never drop and INT 15h sets the carry.
# With JOY_USB, the gamepad is passed through on an xHCI controller of its own: the kernel takes it, JOYSTICK lists
# it, and the game port has joystick A, its axes dropping and INT 15h clearing the carry.
# Prints the log between JOY-BEGIN and JOY-END, then a line for each check, and exits with the number that failed.
# Its files are in build/<preset>/lemu/m27-joystick: once every check has passed, only serial.log stays there.
#
# Environment:
#   JOY_USB  a USB gamepad of the host's to pass through, as vendor:product (lsusb's ID), such as 045e:028e for an
#            Xbox 360 controller; the user needs to write its /dev/bus/usb node, and QEMU needs libusb (see
#            tests/lemu/vms/run-vm.sh's USB_HOST) (default: none)
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: qemu-system-x86_64; LEMU's works too)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-qemu-system-x86_64}"
accel="${ACCEL:--accel kvm -cpu host}"
state="$root/build/$preset/lemu"
work="$state/m27-joystick"
vars="$work/vars.fd"
log="$work/serial.log"
usb="${JOY_USB:-}"

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"
ini="$work/joystick.ini"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null

# Seventeen kinds of devices, one more than the kernel keeps.
for n in $(seq 1 17); do
    printf '[%04X:%04X]\r\nName=Test %d\r\nAxis1=0,128,255,0\r\nAxis2=10,120,250,5\r\n' "$n" "$n" "$n"
done >"$ini"

mcopy -o -i "$boot@@1M" "$ini" ::/DOS64/JOYSTICK.INI

{
    printf '%s\r\n' 'PATH C:\DOS64' 'ECHO JOY-BEGIN > AUX' 'DELAY 3' \
        'ECHO == list > AUX' 'JOYSTICK > AUX' 'ECHO EXIT %? > AUX' \
        'ECHO == usage > AUX' 'JOYSTICK /? > AUX' \
        'ECHO == bad > AUX' 'JOYSTICK /X > AUX' 'ECHO EXIT %? > AUX'

    # With no joystick, JOYSTICK 1 says so; with one, it would wait for a key.
    [ -n "$usb" ] || printf '%s\r\n' 'ECHO == show > AUX' 'JOYSTICK 1 > AUX' 'ECHO EXIT %? > AUX'

    printf '%s\r\n' 'ECHO == load > AUX' 'JOYSTICK /LOAD > AUX' 'ECHO EXIT %? > AUX' \
        'ECHO == port > AUX' 'C:\TESTS\JOYPORT F' 'TYPE C:\JOYPORT.TXT > AUX' \
        'ECHO JOY-END > AUX' 'REBOOT /P'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

passthrough=()

if [ -n "$usb" ]; then
    passthrough=(-device qemu-xhci,id=joyxhci
                 -device "usb-host,bus=joyxhci.0,vendorid=0x${usb%%:*},productid=0x${usb##*:}")
fi

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-300}" "$qemu" -name dos64-m27-joystick -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    "${passthrough[@]}" "$@"

out="$(tr -d '\r' <"$log")"
sed -n '/JOY-BEGIN/,/JOY-END/p' <<<"$out"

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

check 'JOYSTICK /? shows its usage' 1 '^JOYSTICK /LOAD$'
check 'a wrong switch is refused' 1 '^Invalid parameter - /X$'
check 'JOYSTICK /LOAD sets 16 calibrations and is refused the 17th' 1 '^The calibration of 0011:0011 cannot be set\.$'
none 'the first 16 are set' '^The calibration of 00(0[0-9A-F]|10):00(0[0-9A-F]|10) cannot be set'

if [ -z "$usb" ]; then
    check 'no joystick is found' 1 '^No joystick or gamepad was found\.$'
    check 'JOYSTICK 1 says there is none' 1 '^There is no joystick 1\.$'
    check "the game port's axes never drop" 1 '^PORT=FF COUNTS=2000 2000 2000 2000'
    check 'INT 15h AH=84h DX=0 sets the carry' 1 '^BUTTONS: CF=1 AL=F0$'
    check 'INT 15h AH=84h DX=1 sets the carry' 1 '^POSITIONS: CF=1 AX=0000 BX=0000 CX=0000 DX=0000$'
else
    check 'the kernel takes the gamepad' 1 '\[joystick\] 0: '
    check 'JOYSTICK lists it' 1 '^1: .*\([0-9A-F]{4}:[0-9A-F]{4}\), '
    check "joystick A's axes drop" 1 '^PORT=[0-9A-F]{2} COUNTS=(0[0-9A-F]{3} ){2}'
    check 'INT 15h AH=84h DX=0 clears the carry' 1 '^BUTTONS: CF=0 '
    check 'INT 15h AH=84h DX=1 clears the carry' 1 '^POSITIONS: CF=0 '
fi

check 'the end was reached' 1 'JOY-END'

# Once every check has passed, the disks go and the log stays (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m27-joystick

exit "$failed"