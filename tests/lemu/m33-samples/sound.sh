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
# M33's sound, joystick and device samples, run without a person: built in \DEV\SAMPLES with MAKE and with NINJA, then
# each run, its output checked on COM1 and the sound it made in QEMU's wav backend.
#
# Usage: tests/lemu/m33-samples/sound.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh, with an Intel HDA card whose duplex codec plays into a WAV file
# and an AC97 card whose input records silence (QEMU's wav backend records nothing), an xHCI controller with a hub, a
# keyboard on the hub and a tablet, and no Bluetooth controller. Its AUTOEXEC.BAT writes what it does to COM1: the
# samples deleted and built with MAKE, deleted again and built with NINJA, then DEVICES, BEEP, TONE, WAVPLAY of a
# 400 Hz tone made here, WAVREC from the AC97 card, PIANO, JOYSTICK, USBDEVS, USBDEVS /W while a mouse is plugged
# into the hub and pulled out, PCIDEVS, BTDEVS, POWER, UEFIVARS and SMBIOS, and POWER /OFF switches it off. The keys
# of TONE, PIANO, JOYSTICK and USBDEVS /W are sent on QEMU's monitor once COM1 shows each has started. Prints the log
# between SND-BEGIN and SND-END, then a line for each check, and exits with the number that failed. Its files are in
# build/<preset>/lemu/m33-sound: once every check has passed, only serial.log and audio.wav stay there.
#
# The disk needs \DEV's clang, which a build without DOS64_BUILD_LLVM lacks: DEV_DIR names a staged \DEV whose BIN,
# INCLUDE, LIB, SHARE and DEVVARS.BAT are put on the disk when the build's has no BIN; the samples are the build's.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   DEV_DIR  a staged \DEV with clang (default: build/<preset>/stage/DEV)
#   QEMU     the QEMU to run (default: qemu-system-x86_64; LEMU's works too)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM
#   TIMEOUT  seconds the run may take (default: 3600)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-qemu-system-x86_64}"
accel="${ACCEL:--accel kvm -cpu host}"
dev="${DEV_DIR:-$root/build/$preset/stage/DEV}"
state="$root/build/$preset/lemu"
work="$state/m33-sound"
vars="$work/vars.fd"
log="$work/serial.log"
wav="$work/audio.wav"
monitor="$work/monitor.sock"
boot="$work/boot.img"
batch="$work/autoexec.bat"

samples=(devices wavplay wavrec piano joystick usbdevs pcidevs btdevs power uefivars smbios beep tone)

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

live="$root/build/$preset/stage-live"

if [ -d "$live/DEV/BIN" ]; then
    PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" --size 2048 >/dev/null || exit 1
else
    if [ ! -d "$dev/BIN" ]; then
        echo "sound.sh: the build has no \\DEV\\BIN and DEV_DIR ($dev) none either" >&2
        exit 1
    fi

    # The disk of make-disk.sh, from a copy of the staged tree with the other \DEV's tools in it.
    mkdir -p "$work/root"
    cp -a --reflink=auto "$live/." "$work/root/"
    cp -a --reflink=auto "$dev/BIN" "$dev/INCLUDE" "$dev/LIB" "$dev/SHARE" "$dev/DEVVARS.BAT" "$work/root/DEV/"
    "$root/build/$preset/host-tools/tools/mkimage/mkimage" disk --output "$boot" --root "$work/root" --label DOS64 \
        --size 2048 >/dev/null || exit 1
    rm -rf "$work/root"
fi

# A second of 400 Hz, 16-bit mono at 22050 Hz, at a third of the loudest, for WAVPLAY.
python3 -I - "$work/t400.wav" <<'EOF'
import math, struct, sys
rate, frames = 22050, 22050
data = b"".join(struct.pack("<h", int(32767 / 3 * math.sin(2 * math.pi * 400 * i / rate))) for i in range(frames))
fmt = struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
header = b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + fmt
open(sys.argv[1], "wb").write(header + b"data" + struct.pack("<I", len(data)) + data)
EOF
mcopy -o -i "$boot@@1M" "$work/t400.wav" ::/T400.WAV

{
    printf '%s\r\n' 'PATH C:\DOS64' 'ECHO SND-BEGIN > AUX' 'DEVLOAD C:\DOS64\HDA.SYS > AUX' \
        'DEVLOAD C:\DOS64\AC97.SYS > AUX' 'CALL C:\DEV\DEVVARS' 'CD \DEV\SAMPLES'

    targets=""
    for s in "${samples[@]}"; do targets+=" $s/$s.exe"; done

    printf '%s\r\n' 'ECHO == make > AUX'
    for s in "${samples[@]}"; do printf 'DEL %s\\%s.EXE\r\n' "${s^^}" "${s^^}"; done
    printf '%s\r\n' "MAKE$targets >& AUX" 'ECHO EXIT %? > AUX' "MAKE$targets >& AUX"

    printf '%s\r\n' 'ECHO == ninja > AUX'
    for s in "${samples[@]}"; do printf 'DEL %s\\%s.EXE\r\n' "${s^^}" "${s^^}"; done
    printf '%s\r\n' "NINJA$targets >& AUX" 'ECHO EXIT %? > AUX' "NINJA$targets >& AUX"
    for s in "${samples[@]}"; do printf 'IF EXIST %s\\%s.EXE ECHO BUILT %s > AUX\r\n' "${s^^}" "${s^^}" "${s^^}"; done

    printf '%s\r\n' 'ECHO == devices > AUX' 'DEVICES\DEVICES > AUX' 'DEVICES\DEVICES /V:0,MASTER,90,80 > AUX' \
        'DEVICES\DEVICES /I:1 > AUX' 'DEVICES\DEVICES /X > AUX' \
        'ECHO == beep > AUX' 'C:\DEV\SAMPLES\BEEP\BEEP.EXE 400 300 > AUX' \
        'ECHO == tone > AUX' 'TONE\TONE > AUX' \
        'ECHO == wavplay > AUX' 'WAVPLAY\WAVPLAY C:\T400.WAV > AUX' \
        'ECHO == wavrec > AUX' 'WAVREC\WAVREC C:\REC.WAV 2 > AUX' 'WAVPLAY\WAVPLAY C:\REC.WAV > AUX' \
        'ECHO == piano > AUX' 'PIANO\PIANO > AUX' \
        'ECHO == joystick > AUX' 'JOYSTICK\JOYSTICK /L > AUX' 'JOYSTICK\JOYSTICK > AUX' 'ECHO JOYSTICK-DONE > AUX' \
        'ECHO == usbdevs > AUX' 'USBDEVS\USBDEVS > AUX' 'USBDEVS\USBDEVS /W > AUX' \
        'ECHO == pcidevs > AUX' 'PCIDEVS\PCIDEVS > AUX' \
        'ECHO == btdevs > AUX' 'BTDEVS\BTDEVS > AUX' 'BTDEVS\BTDEVS /S:2 > AUX' \
        'ECHO == power > AUX' 'POWER\POWER > AUX' 'POWER\POWER /S:4 > AUX' 'POWER\POWER /S:3 > AUX' \
        'POWER\POWER /T:0,30 > AUX' 'POWER\POWER /T:5 > AUX' \
        'ECHO == uefivars > AUX' 'UEFIVARS\UEFIVARS > AUX' 'UEFIVARS\UEFIVARS Lang > AUX' \
        'ECHO == smbios > AUX' 'SMBIOS\SMBIOS /A > AUX' \
        'ECHO SND-END > AUX' 'POWER\POWER /OFF > AUX'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

rm -f "$log" "$wav"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-3600}" "$qemu" -name dos64-m33-sound -machine q35 $accel -m 1024 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -audiodev "wav,id=snd0,path=$wav" -device intel-hda,id=hda -device hda-duplex,bus=hda.0,audiodev=snd0 \
    -audiodev none,id=snd1 -device AC97,audiodev=snd1 \
    -device qemu-xhci,id=xhci -device usb-hub,bus=xhci.0,port=1,id=hub -device usb-kbd,bus=xhci.0,port=1.1 \
    -device usb-tablet,bus=xhci.0,port=2 -monitor "unix:$monitor,server,nowait" "$@" &
vm=$!

# Waits until COM1 shows <pattern>, or the VM ends; 0 when it showed it.
wait_for()
{
    while kill -0 "$vm" 2>/dev/null; do
        tr -d '\r' 2>/dev/null <"$log" | grep -E "$1" >/dev/null && return 0
        sleep 1
    done

    return 1
}

# Sends QEMU's monitor a command.
send() { printf '%s\n' "$1" | socat - "UNIX-CONNECT:$monitor" >/dev/null 2>&1; }

# Presses keys, each held <milliseconds>, a moment apart.
keys()
{
    local hold="$1"
    shift

    for key in "$@"; do
        send "sendkey $key $hold"
        sleep 0.5
    done
}

# TONE: up a semitone, the square wave, Space to the triangle, an octave down, then Esc.
wait_for '^A sine wave at 400\.0 Hz' && sleep 1 && keys 100 up 2 spc pgdn && sleep 1 && keys 100 esc

# PIANO: Z, N and Q, each held half a second, then Esc.
wait_for '^Play with these keys' && sleep 1 && keys 500 z n q && sleep 1 && keys 100 esc

# JOYSTICK: a key to show them, a second of "plug one in", and a key to end.
wait_for '^Press a key to show them' && sleep 1 && keys 100 spc && sleep 2 && keys 100 spc

# USBDEVS /W: a mouse plugged into the hub's second port, then pulled out, then a key to end.
if wait_for '^Watching for devices'; then
    sleep 2
    send 'device_add usb-mouse,bus=xhci.0,port=1.2,id=hotmouse'
    wait_for 'devices:$' && sleep 2
    send 'device_del hotmouse'
    sleep 3
    keys 100 spc
fi

wait "$vm"

out="$(tr -d '\r' <"$log")"
sed -n '/SND-BEGIN/,/SND-END/p' <<<"$out"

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

check 'MAKE and NINJA build them' 2 '^EXIT 0$'
check 'MAKE finds nothing to do the second time' 1 "make: Nothing to be done|is up to date"
check 'NINJA finds nothing to do the second time' 1 '^ninja: no work to do\.$'
check 'every sample is built' "${#samples[@]}" '^BUILT '
none 'no compiler warnings or errors' '(warning|error):'

check 'DEVICES lists the HDA card' 1 '^Device 0: .*plays by default'
check 'DEVICES lists the AC97 card' 1 '^Device 1: '
check 'DEVICES shows the stream formats' 1 'Streams that play: .*44100 Hz stereo 16-bit'
check 'DEVICES shows the volumes' 1 '^ +MASTER +left +[0-9]+%, right +[0-9]+%'
check 'DEVICES sets a volume' 1 '^ +MASTER +left +90%, right +80%'
check 'DEVICES chooses the input' 1 '^Device 1 now records by default\.'
check 'DEVICES refuses a wrong switch' 1 '^DEVICES \[/O:n\]'
check 'BEEP sounds a tone' 1 '^400 Hz for 300 ms'
check 'TONE starts at 400 Hz' 1 '^A sine wave at 400\.0 Hz'
check 'TONE goes up a semitone' 1 '^A sine wave at 423\.8 Hz'
check 'TONE changes the wave' 1 '^A square wave at 423\.8 Hz'
check 'TONE goes to the triangle' 1 '^A triangle wave at 423\.8 Hz'
check 'TONE goes down an octave' 1 '^A triangle wave at 211\.9 Hz'
check 'WAVPLAY reads the WAV file' 1 'T400\.WAV: 22050 Hz, 16-bit mono, 1\.0 seconds'
check 'WAVPLAY plays it to the end' 2 'Played to the end'
check 'WAVREC records from the AC97 card' 1 'C:\\REC\.WAV: 2\.0 seconds recorded'
check 'WAVPLAY reads what WAVREC wrote' 1 'REC\.WAV: 22050 Hz, 16-bit mono, 2\.0 seconds'
check 'PIANO plays C4' 1 '^C4, 261\.6 Hz'
check 'PIANO plays A4' 1 '^A4, 440\.0 Hz'
check 'PIANO plays C5' 1 '^C5, 523\.3 Hz'
check 'JOYSTICK finds no joystick' 2 '^There is no joystick or gamepad\.'
check 'JOYSTICK ends at a key' 1 '^JOYSTICK-DONE'
check 'USBDEVS lists the hub' 1 '^[a-z]+[0-9]+:[0-9]+ +[0-9A-F]{4}:[0-9A-F]{4}, .*class 09 \(hub\)'
check 'USBDEVS finds the keyboard on the hub' 1 'On port 1 of the hub at [a-z]+[0-9]+:[0-9]+'
check 'USBDEVS shows the HID interfaces' 2 'Interface 0: class 03 \(HID\)'
check 'USBDEVS /W sees the mouse come and go' 2 '^At [0-9:]+, [0-9]+ devices:'
check 'USBDEVS /W finds the mouse on the second port' 1 'On port 2 of the hub at [a-z]+[0-9]+:[0-9]+'
check 'PCIDEVS names the HDA controller' 1 'Intel Corporation .*High Definition Audio Controller'
check 'PCIDEVS names the classes' 1 'class 040300: Audio device, HDA compatible'
check 'PCIDEVS shows the BARs' 1 'BAR [0-5]: memory [0-9A-F]+, [0-9]+ KB'
check 'PCIDEVS shows the interrupts' 1 'Interrupt: pin INT[A-D]#, line [0-9]+'
check 'BTDEVS finds no controller' 2 '^There is no Bluetooth controller\.'
check 'POWER shows the source' 4 '^Power from: '
check 'POWER changes the setting' 1 '^The setting was [0-9], and is 4\.'
check 'POWER shows the setting' 1 '^Setting: +4, advanced, at its most'
check 'POWER shows the power timers' 4 '^Sleep: +after 0 seconds unused; this computer cannot sleep'
check 'POWER sets the time to turn off' 1 '^Turn off: +after 1800 seconds unused'
check 'POWER is refused a time to sleep' 1 '^This computer cannot do that'
check 'UEFIVARS lists the variables' 1 '^[0-9]+ variables\.'
check 'UEFIVARS shows BootOrder' 1 '^BootOrder, of 8BE4DF61-93CA-11D2-AA0D-00E098032B8C'
check 'UEFIVARS shows the boot entries' 1 '^  Boot[0-9A-F]{4}: '
check 'UEFIVARS shows Lang' 1 '^Lang, of 8BE4DF61'
check 'SMBIOS shows the system' 1 '^System: +QEMU Standard PC'
check 'SMBIOS shows the BIOS' 1 '^BIOS: '
check 'SMBIOS shows the processors' 1 '^Processor: '
check 'SMBIOS shows the memory' 1 '^Memory: .*[0-9]+ MB'
check 'SMBIOS lists the structures' 3 '^Type +[0-9]+, handle [0-9A-F]{4}, [0-9]+ bytes'
check 'the end was reached' 1 'SND-END'
check 'POWER /OFF turns it off' 1 '^Turning the computer off\.'

# The sound: QEMU's wav backend keeps what the HDA card played. BEEP's 400 Hz, TONE's 400 Hz, WAVPLAY's 400 Hz and
# PIANO's notes are each found in tenths of a second at about their pitch.
if [ -s "$wav" ]; then
    sound="$(python3 -I "$root/tests/lemu/m16-audio/wavcheck.py" "$wav")"
    loud400="$(grep -Ec ': +(39|40|41)[0-9] Hz' <<<"$sound")"

    if [ "$loud400" -ge 20 ]; then
        echo "PASS: 400 Hz is heard ($loud400 tenths)"
    else
        echo "FAIL: 400 Hz is heard ($loud400 tenths)"
        failed=$((failed + 1))
    fi

    if grep -Eq ': +(21[0-9]|20[0-9]) Hz' <<<"$sound" && grep -Eq ': +(42[0-9]|41[5-9]) Hz' <<<"$sound"; then
        echo "PASS: TONE's other pitches are heard"
    else
        echo "FAIL: TONE's other pitches are heard"
        failed=$((failed + 1))
    fi
else
    echo "FAIL: the HDA card played nothing"
    failed=$((failed + 1))
fi

# Once every check has passed, the disks go and the log and the sound stay (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m33-sound/boot.img m33-sound/vars.fd \
    m33-sound/t400.wav m33-sound/autoexec.bat

exit "$failed"