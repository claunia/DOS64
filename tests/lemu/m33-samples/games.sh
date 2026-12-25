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
# M33's games and C++ samples, run without a person: SNAKE, DICE, GALLERY and CPPDEMO built in \DEV\SAMPLES with MAKE
# and with NINJA, then each run, played with keys and the mouse sent through QEMU's monitor.
#
# Usage: tests/lemu/m33-samples/games.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh, with an Intel HDA card whose sound goes to a WAV file, and an
# AUTOEXEC.BAT that writes what it does to COM1 and switches off. It deletes the four programs the build put in
# \DEV\SAMPLES, builds them with MAKE, deletes them again and builds them with NINJA, then runs:
#
# 1. CPPDEMO, whose checks all pass, ending with code 0.
# 2. SNAKE: the screen, taken with QEMU's screendump, has the walls, the snake and the food; Up turns the snake, which
#    runs into the top wall and the game ends, its message on the screen; Enter plays again, and Space held for a
#    while makes the snake run into the right wall sooner than it would walk there; Esc ends it, and SNAKE writes its
#    score.
# 3. DICE 7: the screen, read through the kernel's debug monitor on COM1, has the dice and the sheet; Space rolls, 1
#    holds the first die, a click of the mouse on the second holds it too, Enter scores the first row, and the round
#    goes on to the second; Esc ends, and DICE writes the points.
# 4. GALLERY: the screen has the sky, the targets and the sight; three clicks shoot three times, which the program
#    counts, and Esc ends.
#
# The sound the card played, in the WAV file, must not be silent and must be low: the median pitch of its loud parts
# under 500 Hz. Prints a line for each check and exits with the number that failed. Its files are in
# build/<preset>/lemu/m33-games: once every check has passed, only serial.log and screens.log stay there.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug); built with \DEV's clang (DOS64_BUILD_LLVM)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM
#   NAME     the VM's name (default: m33-games)
#   TIMEOUT  seconds the VM may run (default: 2400)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
work="$root/build/$preset/lemu/m33-games"
vars="$work/vars.fd"
log="$work/serial.log"
screens="$work/screens.log"
wav="$work/audio.wav"

rm -rf "$work"
mkdir -p "$work"

sockets="$(mktemp -d)"
monitor="$sockets/monitor.sock"
serial="$sockets/serial.sock"
trap 'rm -rf "$sockets"' EXIT
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null

programs="snake/snake.exe dice/dice.exe gallery/gallery.exe cppdemo/cppdemo.exe"
delete='DEL SNAKE\SNAKE.EXE DICE\DICE.EXE GALLERY\GALLERY.EXE CPPDEMO\CPPDEMO.EXE'

{
    printf '%s\r\n' 'PATH C:\DOS64' 'DEVLOAD C:\DOS64\HDA.SYS > AUX' 'CALL C:\DEV\DEVVARS' 'CD \DEV\SAMPLES' \
        'ECHO GAMES-BEGIN > AUX' "$delete" \
        "MAKE $programs > AUX" 'ECHO MAKE %? > AUX'

    for program in SNAKE DICE GALLERY CPPDEMO; do
        printf '%s\r\n' "IF EXIST $program\\$program.EXE ECHO MADE $program > AUX"
    done

    printf '%s\r\n' "$delete" "NINJA $programs > AUX" 'ECHO NINJA %? > AUX'

    for program in SNAKE DICE GALLERY CPPDEMO; do
        printf '%s\r\n' "IF EXIST $program\\$program.EXE ECHO NINJA-BUILT $program > AUX"
    done

    printf '%s\r\n' 'ECHO == cppdemo > AUX' 'CPPDEMO\CPPDEMO > AUX' 'ECHO CPPDEMO-EXIT %? > AUX' \
        'ECHO == snake > AUX' 'SNAKE\SNAKE > AUX' 'ECHO SNAKE-EXIT %? > AUX' \
        'ECHO == dice > AUX' 'DICE\DICE 7 > AUX' 'ECHO DICE-EXIT %? > AUX' \
        'ECHO == gallery > AUX' 'GALLERY\GALLERY > AUX' 'ECHO GALLERY-EXIT %? > AUX' \
        'ECHO GAMES-END > AUX' 'REBOOT /P'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

# shellcheck disable=SC2086
timeout "${TIMEOUT:-2400}" "$qemu" -name "${NAME:-m33-games}" -machine q35 $accel -m 1024 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" \
    -chardev "socket,id=com1,path=$serial,server=on,wait=off,logfile=$log" -serial chardev:com1 -serial null \
    -device ahci,id=ahci -drive "if=none,id=boot,format=raw,file=$boot" \
    -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -audiodev "wav,id=snd0,path=$wav" -device intel-hda -device hda-duplex,audiodev=snd0 \
    -monitor "unix:$monitor,server,nowait" "$@" &
vm=$!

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

# A check passes when <pattern> is found in <text>.
check()
{
    if grep -Eq -- "$3" <<<"$2"; then pass "$1"; else fail "$1"; fi
}

# Waits until the log has <pattern>, or the VM is gone.
wait_log()
{
    for _ in $(seq 1 4800); do
        grep -q -- "$1" "$log" 2>/dev/null && return 0
        kill -0 "$vm" 2>/dev/null || return 1
        sleep 0.5
    done

    return 1
}

# A command for QEMU's monitor.
hmp()
{
    echo "$1" | socat - "UNIX-CONNECT:$monitor" >/dev/null 2>&1
}

# Sends keys to the VM, one QEMU key name each.
keys()
{
    for k in "$@"; do
        hmp "sendkey $k"
        sleep 0.2
    done
}

# A click of the mouse's left button where the pointer is.
click()
{
    hmp 'mouse_button 1'
    sleep 0.2
    hmp 'mouse_button 0'
    sleep 0.2
}

# Moves the mouse by <dx>, <dy> counts, a few at a time, as a hand would.
move()
{
    local dx="$1" dy="$2" sx sy

    while [ "$dx" -ne 0 ] || [ "$dy" -ne 0 ]; do
        sx=$((dx > 4 ? 4 : dx < -4 ? -4 : dx))
        sy=$((dy > 4 ? 4 : dy < -4 ? -4 : dy))
        hmp "mouse_move $sx $sy"
        sleep 0.03
        dx=$((dx - sx))
        dy=$((dy - sy))
    done
}

# The screen in a PPM file, <name>.ppm in the work directory, through QEMU's screendump.
dump()
{
    rm -f "$work/$1.ppm"
    hmp "screendump $work/$1.ppm"

    for _ in $(seq 1 20); do
        [ -s "$work/$1.ppm" ] && break
        sleep 0.25
    done
}

# How many pixels of the colour <r,g,b> the screendump <name> has.
pixels()
{
    python3 -I - "$work/$1.ppm" "$2" <<'EOF'
import sys

data = open(sys.argv[1], 'rb').read()
# P6, its width, height and largest value, each after white space, then the pixels.
fields, at = [], 2
while len(fields) < 3:
    while data[at:at + 1].isspace():
        at += 1
    start = at
    while not data[at:at + 1].isspace():
        at += 1
    fields.append(int(data[start:at]))
pixels = data[at + 1:]
want = [int(c) for c in sys.argv[2].split(',')]
# The DAC's 6 bits a colour come to 8 bits on the display, rounded one way or another: a few steps either side match.
near = [bytes(range(max(0, c - 6), min(255, c + 6) + 1)) for c in want]
print(sum(1 for i in range(0, len(pixels), 3) if all(pixels[i + k] in near[k] for k in range(3))))
EOF
}

# Where the pixels of the colour <r,g,b> are in the screendump <name>: their mean column and row.
centre()
{
    python3 -I - "$work/$1.ppm" "$2" <<'EOF'
import sys

data = open(sys.argv[1], 'rb').read()
fields, at = [], 2
while len(fields) < 3:
    while data[at:at + 1].isspace():
        at += 1
    start = at
    while not data[at:at + 1].isspace():
        at += 1
    fields.append(int(data[start:at]))
width = fields[0]
pixels = data[at + 1:]
want = [int(c) for c in sys.argv[2].split(',')]
near = [bytes(range(max(0, c - 6), min(255, c + 6) + 1)) for c in want]
found = [(i // 3 % width, i // 3 // width) for i in range(0, len(pixels), 3)
         if all(pixels[i + k] in near[k] for k in range(3))]
print('%d %d' % (sum(p[0] for p in found) // len(found), sum(p[1] for p in found) // len(found)) if found else '0 0')
EOF
}

# Checks that the screendump <name> has at least <count> pixels of <r,g,b>.
check_pixels()
{
    local n

    n="$(pixels "$2" "$3")"

    if [ "${n:-0}" -ge "$4" ]; then pass "$1 ($n pixels)"; else fail "$1 (${n:-0} pixels of $3, $4 wanted)"; fi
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
            grep -Eq -- "$pattern" <<<"$shown" || missing="$pattern"
        done

        [ -z "$missing" ] && break
        sleep 0.5
    done

    if [ -z "$missing" ]; then pass "$name"; else fail "$name (no \"$missing\")"; fi
}

# The standard VGA palette's colours, as the screendump has them.
light_green='85,255,85'
light_red='255,85,85'
brown='170,85,0'
yellow='255,255,85'
red='170,0,0'

if wait_log '== cppdemo'; then
    out="$(tr -d '\r' <"$log")"
    sed -n '/GAMES-BEGIN/,/== cppdemo/p' <<<"$out"
    check "MAKE builds the four samples" "$out" '^MAKE 0$'

    for program in SNAKE DICE GALLERY CPPDEMO; do
        check "MAKE made $program.EXE" "$out" "^MADE $program\$"
        check "NINJA made $program.EXE" "$out" "^NINJA-BUILT $program\$"
    done

    check "NINJA builds the four samples" "$out" '^NINJA 0$'
else
    fail "the samples are built"
fi

# ----- CPPDEMO

if wait_log 'CPPDEMO-EXIT'; then
    out="$(tr -d '\r' <"$log" | sed -n '/== cppdemo/,/CPPDEMO-EXIT/p')"
    echo "$out"

    for part in Classes Templates Containers Strings Streams Exceptions RTTI; do
        check "CPPDEMO: its part $part" "$out" "^$part\$"
    done

    check "CPPDEMO: no check fails" "$out" '^Every check passed: 0 failed$'
    check "CPPDEMO: a typeid's name" "$out" 'typeid name +[^ ]*Circle'
    check "CPPDEMO: ends with code 0" "$out" '^CPPDEMO-EXIT 0$'
fi

# ----- SNAKE

if wait_log '== snake'; then
    # The snake waits for an arrow before it moves.
    sleep 4
    dump snake-start
    check_pixels "SNAKE: the walls" snake-start "$brown" 4000
    check_pixels "SNAKE: the snake's head" snake-start "$light_green" 49
    check_pixels "SNAKE: the food" snake-start "$light_red" 49
    read -r x0 y0 <<<"$(centre snake-start "$light_green")"

    # The food is the light red there is until the game ends; its message, in the same colour, is several times more.
    food="$(pixels snake-start "$light_red")"
    message=$((food * 4))

    # Up: the snake starts, going up, and runs into the top wall, ten cells away, in about a second and a half.
    keys up
    sleep 0.4
    dump snake-up
    read -r x1 y1 <<<"$(centre snake-up "$light_green")"

    if [ "$y1" -lt "$y0" ]; then
        pass "SNAKE: Up starts it upwards ($x0,$y0 to $x1,$y1)"
    else
        fail "SNAKE: Up starts it upwards ($x0,$y0 to $x1,$y1)"
    fi

    sleep 2.5
    dump snake-over
    check_pixels "SNAKE: it runs into the wall, and the game is over" snake-over "$light_red" "$message"

    # Enter plays again, the snake waiting for an arrow; Right starts it and Space held makes it run, into the right
    # wall 18 cells away in about a second, where walking would take two and a half.
    keys ret
    sleep 1
    dump snake-again
    n="$(pixels snake-again "$light_red")"

    if [ "${n:-0}" -lt "$message" ]; then pass "SNAKE: Enter plays again"; else fail "SNAKE: Enter plays again"; fi

    keys right
    hmp 'sendkey spc 1400'
    sleep 1.5
    dump snake-fast
    check_pixels "SNAKE: Space held makes it run into the right wall" snake-fast "$light_red" "$message"
    keys esc

    if wait_log 'SNAKE-EXIT'; then
        out="$(tr -d '\r' <"$log")"
        check "SNAKE: writes its score at the end" "$out" '^SNAKE: last score [0-9]+, best [0-9]+$'
        check "SNAKE: ends with code 0" "$out" '^SNAKE-EXIT 0$'
    fi
fi

# ----- DICE

if wait_log '== dice'; then
    expect "DICE: its screen" 'DICE - a game of five dice' 'Round 1 of 13' 'Roll \(3 left\)' 'Ones' 'Any dice' \
        'Total +0'
    keys spc
    expect "DICE: Space rolls" 'Roll \(2 left\)'
    keys 1
    expect "DICE: 1 holds the first die" '^ +HELD +2 +3'

    # The pointer to the top left corner, then to the middle of the second die: row 6, column 18, at 8 of the mouse's
    # pixels a cell, where a count of QEMU's mouse moves the pointer 2 pixels across and 1 down.
    move -400 -300
    move 74 52
    click
    expect "DICE: a click holds the second die" '^ +HELD +HELD +3'

    keys ret
    expect "DICE: Enter scores the first row, and the second round starts" 'Round 2 of 13' 'Roll \(3 left\)'
    keys esc

    if wait_log 'DICE-EXIT'; then
        out="$(tr -d '\r' <"$log")"
        check "DICE: writes its points at the end" "$out" '^DICE: [0-9]+ points after 1 rounds$'
        check "DICE: ends with code 0" "$out" '^DICE-EXIT 0$'
    fi
fi

# ----- GALLERY

if wait_log '== gallery'; then
    sleep 3
    dump gallery
    check_pixels "GALLERY: the targets' red rings" gallery "$red" 600
    check_pixels "GALLERY: the sight" gallery "$yellow" 20
    check_pixels "GALLERY: the grass" gallery '0,170,0' 5000

    for _ in 1 2 3; do
        click
        sleep 0.4
    done

    keys esc

    if wait_log 'GALLERY-EXIT'; then
        out="$(tr -d '\r' <"$log")"
        check "GALLERY: counts the three shots" "$out" '^GALLERY: [0-9]+ points, [0-9]+ hits of 3 shots, best [0-9]+$'
        check "GALLERY: ends with code 0" "$out" '^GALLERY-EXIT 0$'
    fi
fi

wait "$vm"

out="$(tr -d '\r' <"$log")"
check "the scenario ends" "$out" 'GAMES-END'

if grep -Eq 'Exception [0-9A-F]{2}|panic|PANIC' <<<"$out"; then
    fail "nothing faults"
else
    pass "nothing faults"
fi

# The sound: the loud parts of the WAV file, in windows of 20 ms, each one's pitch from how often it crosses zero.
sound="$(python3 -I - "$wav" <<'EOF'
import statistics
import struct
import sys

# QEMU fills in the header's sizes only when it closes the file, which a guest that switches off does not let it do:
# the format is read from the header, and the samples are what follows it, 16 bits each.
data = open(sys.argv[1], 'rb').read()
channels, rate = struct.unpack('<HI', data[22:28])
frames = data[44:len(data) - len(data) % 2]

samples = struct.unpack('<%dh' % (len(frames) // 2), frames)[::channels]
size = rate // 50
pitches = []
for at in range(0, len(samples) - size, size):
    window = samples[at:at + size]
    if max(abs(s) for s in window) < 1000:
        continue
    crossings = sum(1 for a, b in zip(window, window[1:]) if (a < 0) != (b < 0))
    pitches.append(crossings * rate / (2 * size))
print(len(pitches), int(statistics.median(pitches)) if pitches else 0)
EOF
)"
read -r loud pitch <<<"$sound"

if [ "${loud:-0}" -ge 10 ]; then pass "the games sound ($loud loud windows of 20 ms)"; else fail "the games sound"; fi

if [ "${loud:-0}" -ge 10 ] && [ "${pitch:-0}" -lt 500 ]; then
    pass "their sounds are low (a median of $pitch Hz)"
else
    fail "their sounds are low (a median of ${pitch:-0} Hz)"
fi

# Once every check has passed, the disks, the screendumps and the sound go, and the logs stay.
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m33-games

exit "$failed"