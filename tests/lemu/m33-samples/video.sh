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
# M33's samples of video and graphics, run without a person: MODES, GRDEMO, CHARTS, MANDEL, NATIVE, PLASMA, FIRE,
# EDID, SORTDEMO and LIFE built in \DEV\SAMPLES with MAKE and with NINJA, then each run, its output or its screen
# checked.
#
# Usage: tests/lemu/m33-samples/video.sh [extra QEMU arguments...]
#
# Boots a FAT disk made by tests/lemu/vms/make-disk.sh, with the self-hosted SDK of DEV_DIR in \DEV. Its AUTOEXEC.BAT
# deletes the ten programs, builds them with MAKE, deletes them again and builds them with NINJA, writing which were
# made to COM1; then runs EDID, EDID /D and MODES with their output on COM1, and the graphical samples one after the
# other, each announced on COM1. The script takes the screen through QEMU's monitor (screendump) as each shows, checks
# its colours, and drives it with keys (sendkey) and the mouse (mouse_move, mouse_button): MODES /T through every mode,
# a frame in each; GRDEMO's shapes and fills; CHARTS's bars and slices; MANDEL's colours cycling, stopped with Space,
# and its zoom at a click; NATIVE, PLASMA and FIRE moving from one screen to the next; SORTDEMO's quick sort, its bars
# in order at the end; LIFE's generations, stopped, and a cell set with the mouse. SORTDEMO's tones are taken from
# the PC speaker into a WAV file (wavcapture) while it sorts, and their pitch must stay between 100 and 500 Hz.
#
# Prints the log between VID-BEGIN and VID-END, then a line for each check, and exits with the number that failed. Its
# files are in build/<preset>/lemu/m33-video: once every check has passed, only serial.log and the screens, in
# screens/, stay there.
#
# Environment:
#   DEV_DIR  a staged \DEV with BIN\CLANG.EXE, such as build/uefi-debug/stage/DEV of a build with DOS64_BUILD_LLVM
#            (default: this build's own)
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM
#   NAME     the VM's name (default: dos64-m33-video)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
work="$root/build/$preset/lemu/m33-video"
dev="${DEV_DIR:-$root/build/$preset/stage/DEV}"
vars="$work/vars.fd"
log="$work/serial.log"
shots="$work/screens"
wav="$work/sound.wav"
samples=(modes grdemo charts mandel native plasma fire edid sortdemo life)

if [ ! -f "$dev/BIN/CLANG.EXE" ] && [ ! -f "$dev/BIN/clang.exe" ]; then
    echo "video.sh: $dev has no BIN\\CLANG.EXE: set DEV_DIR to a \\DEV staged with DOS64_BUILD_LLVM" >&2
    exit 1
fi

rm -rf "$work"
mkdir -p "$work" "$shots"

# The socket of QEMU's monitor, where its path is short enough for a socket's.
sockets="$(mktemp -d)"
monitor="$sockets/monitor.sock"
trap 'rm -rf "$sockets"' EXIT
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" --size 2048 >/dev/null

# The SDK's tools, headers and libraries beside the samples the disk has, which this build staged.
for part in BIN INCLUDE LIB SHARE; do
    [ -d "$dev/$part" ] && mcopy -s -o -i "$boot@@1M" "$dev/$part" ::/DEV/
done

mcopy -o -i "$boot@@1M" "$dev/DEVVARS.BAT" ::/DEV/DEVVARS.BAT

targets=""
deletes=()
made=()

for s in "${samples[@]}"; do
    targets+=" $s/$s.exe"
    deletes+=("IF EXIST ${s^^}\\${s^^}.EXE DEL ${s^^}\\${s^^}.EXE")
done

{
    printf '%s\r\n' 'PATH C:\DOS64' 'CALL C:\DEV\DEVVARS' 'CD \DEV\SAMPLES' 'ECHO VID-BEGIN > AUX'

    # MAKE, then NINJA, each from no programs, and which programs each made.
    for tool in MAKE NINJA; do
        printf '%s\r\n' "${deletes[@]}" "ECHO == $tool > AUX" "$tool$targets > AUX" "ECHO $tool-EXIT %? > AUX"

        for s in "${samples[@]}"; do
            printf '%s\r\n' "IF EXIST ${s^^}\\${s^^}.EXE ECHO $tool MADE $s > AUX"
        done
    done

    printf '%s\r\n' 'ECHO == edid > AUX' 'EDID\EDID > AUX' 'ECHO EXIT %? > AUX' 'EDID\EDID /D > AUX' \
        'ECHO == modes > AUX' 'MODES\MODES > AUX' 'ECHO EXIT %? > AUX'

    printf '%s\r\n' 'ECHO RUN-modes > AUX' 'MODES\MODES /T > NUL' 'ECHO DONE-modes > AUX'

    for s in grdemo charts mandel native plasma fire sortdemo life; do
        printf '%s\r\n' "ECHO RUN-$s > AUX" "${s^^}\\${s^^}" "ECHO DONE-$s %? > AUX"
    done

    printf '%s\r\n' 'ECHO VID-END > AUX' 'REBOOT /P'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-1800}" "$qemu" -name "${NAME:-dos64-m33-video}" -machine q35 $accel -m 1024 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null \
    -device ahci,id=ahci -drive "if=none,id=boot,format=raw,file=$boot" \
    -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -audiodev none,id=snd0 -machine pcspk-audiodev=snd0 \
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

# Sends a command to QEMU's monitor.
hmp()
{
    echo "$1" | socat - "UNIX-CONNECT:$monitor" >/dev/null 2>&1
}

# Waits until the log has <pattern>, or the VM is gone.
wait_log()
{
    for _ in $(seq 1 3600); do
        grep -q -- "$1" "$log" 2>/dev/null && return 0
        kill -0 "$vm" 2>/dev/null || return 1
        sleep 0.5
    done

    return 1
}

# Takes the screen into screens/<name>.ppm.
shot()
{
    rm -f "$shots/$1.ppm"
    hmp "screendump $shots/$1.ppm"

    # QEMU writes the file while the monitor's command returns: it is whole once its size stops changing.
    local size=0 last=-1

    for _ in $(seq 1 100); do
        size="$(stat -c %s "$shots/$1.ppm" 2>/dev/null || echo 0)"
        [ "$size" -gt 0 ] && [ "$size" = "$last" ] && return 0
        last="$size"
        sleep 0.2
    done

    return 1
}

# Takes the screen until it stays the same for two seconds, as a program that has finished drawing leaves it.
settled()
{
    local last=""

    for i in $(seq 1 120); do
        shot "$1" || return 1

        local sum
        sum="$(md5sum <"$shots/$1.ppm")"
        [ "$sum" = "$last" ] && return 0
        last="$sum"
        sleep 2
    done

    return 1
}

# Measures a screen with Python: prints what <check> finds, as words that the checks match.
measure()
{
    python3 -I - "$@" <<'EOF'
import sys

def load(path):
    data = open(path, 'rb').read()
    fields, i = [], 0
    while len(fields) < 4:
        while data[i:i + 1].isspace(): i += 1
        if data[i:i + 1] == b'#':
            while data[i:i + 1] != b'\n': i += 1
            continue
        j = i
        while not data[j:j + 1].isspace(): j += 1
        fields.append(data[i:j]); i = j
    w, h = int(fields[1]), int(fields[2])
    return w, h, data[i + 1:i + 1 + w * h * 3]

check, path = sys.argv[1], sys.argv[2]
w, h, px = load(path)

def at(x, y):
    o = (y * w + x) * 3
    return px[o], px[o + 1], px[o + 2]

if check == 'colours':
    # Distinct colours over a grid of the screen, and how many points are not black.
    seen, lit = set(), 0
    for y in range(0, h, 2):
        for x in range(0, w, 2):
            c = at(x, y); seen.add(c); lit += c != (0, 0, 0)
    print(f'colours={len(seen)} lit={lit * 400 // (w * h)}')
elif check == 'count':
    # How many points have the colour r,g,b, in thousandths of the screen.
    r, g, b = map(int, sys.argv[3].split(','))
    n = sum(1 for y in range(0, h, 2) for x in range(0, w, 2) if at(x, y) == (r, g, b))
    print(f'count={n * 4000 // (w * h)}')
elif check == 'fire':
    # Points of flame: red ones and yellow ones.
    red = yellow = 0
    for y in range(0, h, 2):
        for x in range(0, w, 2):
            r, g, b = at(x, y)
            red += r > 150 and g < 100
            yellow += r > 200 and g > 150 and b < 100
    print(f'red={red * 4000 // (w * h)} yellow={yellow * 4000 // (w * h)}')
elif check == 'differ':
    # The share of points that differ between two screens, in thousandths.
    w2, h2, px2 = load(sys.argv[3])
    n = sum(1 for o in range(0, min(len(px), len(px2)), 3 * 7) if px[o:o + 3] != px2[o:o + 3])
    print(f'differ={n * 7000 // (w * h)}')
elif check == 'frame':
    # A mode's frame: the white points of the screen's middle row and column, its frame's edges among them.
    white = [x for x in range(w) if at(x, h // 2) == (255, 255, 255)]
    print(f'frame={len(white) >= 2}')
elif check == 'sorted':
    # SORTDEMO's 60 bars in VGA's 640x480, scaled onto the screen: each one's length, which must grow down the screen.
    scale = min(w // 640, h // 480) or 1
    ox, oy = (w - 640 * scale) // 2, (h - 480 * scale) // 2
    lengths = []
    for i in range(60):
        y = oy + (i * 8 + 3) * scale
        n = 0
        while n < 420 and at(ox + (n * scale) + scale // 2, y) != (0, 0, 0): n += 1
        lengths.append(n)
    ok = all(lengths[i] < lengths[i + 1] for i in range(59))
    print(f'sorted={ok} first={lengths[0]} last={lengths[59]}')
EOF
}

# A check of a screen: passes when <pattern> matches what measure finds.
check_screen()
{
    local found

    found="$(measure "${@:3}")"

    if grep -Eq -- "$2" <<<"$found"; then
        pass "$1 ($found)"
    else
        fail "$1 ($found)"
    fi
}

# Python's comparison of a number found: "<name>" <expression> on the words measure printed.
check_value()
{
    local found

    found="$(measure "${@:3}")"

    if python3 -I -c "import sys; v = dict(x.split('=') for x in sys.argv[1].split()); \
                      sys.exit(0 if eval(sys.argv[2], {}, {k: (int(x) if x.isdigit() else x) for k, x in v.items()}) \
                      else 1)" "$found" "$2"; then
        pass "$1 ($found)"
    else
        fail "$1 ($found)"
    fi
}

# ----- Building, EDID and MODES's list

wait_log 'RUN-modes' || fail 'the samples were built and listed'

# ----- MODES /T: every mode, each drawn in, a key for the next

modes=0
framed=0

while ! grep -q 'DONE-modes' "$log" 2>/dev/null && kill -0 "$vm" 2>/dev/null && [ "$modes" -lt 64 ]; do
    settled "modes-$modes" || break

    [ "$(measure frame "$shots/modes-$modes.ppm")" = 'frame=True' ] && framed=$((framed + 1))
    modes=$((modes + 1))
    hmp 'sendkey spc'
    sleep 1
done

if [ "$modes" -ge 10 ] && [ "$framed" -ge 10 ]; then
    pass "MODES /T sets and draws in each mode ($modes screens, $framed with a frame)"
else
    fail "MODES /T sets and draws in each mode ($modes screens, $framed with a frame)"
fi

# ----- GRDEMO

if wait_log 'RUN-grdemo' && settled grdemo; then
    check_value 'GRDEMO draws in many colours' 'colours >= 20' colours "$shots/grdemo.ppm"
    check_value "GRDEMO's flood fill fills the star" 'count >= 2' count "$shots/grdemo.ppm" 255,85,255
    check_value "GRDEMO's flood fill fills the ellipse around it" 'count >= 4' count "$shots/grdemo.ppm" 0,0,170
fi

hmp 'sendkey spc'

# ----- CHARTS

if wait_log 'RUN-charts' && settled charts; then
    check_value "CHARTS draws the disks' bars, line and slice" 'count >= 6' count "$shots/charts.ppm" 255,85,85
    check_value "CHARTS draws the modems' bars, line and slice" 'count >= 5' count "$shots/charts.ppm" 85,255,85
    check_value "CHARTS draws the mice's bars, line and slice" 'count >= 4' count "$shots/charts.ppm" 85,85,255
fi

hmp 'sendkey spc'

# ----- MANDEL: the colours cycle; Space stops them; a click zooms in

if wait_log 'RUN-mandel'; then
    sleep 20
    shot mandel-1
    sleep 2
    shot mandel-2
    check_value 'MANDEL draws the set in many colours' 'colours >= 60' colours "$shots/mandel-1.ppm"
    check_value "MANDEL's colours cycle through the DAC" 'differ >= 100' differ "$shots/mandel-1.ppm" \
        "$shots/mandel-2.ppm"
    hmp 'sendkey spc'
    settled mandel-stopped
    hmp 'mouse_move 40 20'
    hmp 'mouse_button 1'
    sleep 0.5
    hmp 'mouse_button 0'
    sleep 2
    settled mandel-zoomed
    check_value 'MANDEL zooms in at a click' 'differ >= 300' differ "$shots/mandel-stopped.ppm" \
        "$shots/mandel-zoomed.ppm"
fi

hmp 'sendkey esc'

# ----- NATIVE, PLASMA and FIRE: moving pictures

for s in native plasma fire; do
    wait_log "RUN-$s" || continue
    sleep 10
    shot "$s-1"
    sleep 2
    shot "$s-2"
    check_value "${s^^} moves from one frame to the next" 'differ >= 50' differ "$shots/$s-1.ppm" "$shots/$s-2.ppm"

    case "$s" in
    native) check_value 'NATIVE draws its squares on the display' 'colours >= 10' colours "$shots/$s-1.ppm" ;;
    plasma) check_value 'PLASMA draws in many colours' 'colours >= 100' colours "$shots/$s-1.ppm" ;;
    fire) check_value 'FIRE draws red and yellow flames' 'red >= 20 and yellow >= 20' fire "$shots/$s-1.ppm" ;;
    esac

    hmp 'sendkey spc'
done

# ----- SORTDEMO: the quick sort, its bars in order at the end

if wait_log 'RUN-sortdemo'; then
    settled sortdemo-start
    check_value 'SORTDEMO shuffles its bars' "sorted == 'False'" sorted "$shots/sortdemo-start.ppm"
    hmp "wavcapture $wav snd0 8000 16 1"
    hmp 'sendkey q'
    sleep 3
    settled sortdemo-sorted
    hmp 'stopcapture 0'
    check_value "SORTDEMO's quick sort puts the bars in order" "sorted == 'True'" sorted "$shots/sortdemo-sorted.ppm"
    hmp 'sendkey esc'
fi

# ----- LIFE: generations, stopped, a cell set with the mouse

if wait_log 'RUN-life'; then
    sleep 10
    shot life-1
    sleep 3
    shot life-2
    check_value "LIFE's generations go by" 'differ >= 2' differ "$shots/life-1.ppm" "$shots/life-2.ppm"
    hmp 'sendkey c'
    hmp 'sendkey spc'
    settled life-stopped
    hmp 'mouse_move -30 -10'
    hmp 'mouse_button 1'
    hmp 'mouse_move 20 0'
    sleep 0.5
    hmp 'mouse_button 0'
    settled life-drawn
    check_value 'LIFE sets cells with the mouse' 'differ >= 1' differ "$shots/life-stopped.ppm" "$shots/life-drawn.ppm"
    hmp 'sendkey esc'
fi

wait_log 'VID-END'
wait "$vm"

# ----- The log

out="$(tr -d '\r' <"$log")"
sed -n '/VID-BEGIN/,/VID-END/p' <<<"$out"

# A check passes when <pattern> is found at least <count> times.
check()
{
    local found

    found="$(grep -Ec -- "$3" <<<"$out")"

    if [ "$found" -ge "$2" ]; then
        pass "$1"
    else
        fail "$1 ($found of $2)"
    fi
}

for tool in MAKE NINJA; do
    for s in "${samples[@]}"; do
        check "$tool builds ${s^^}" 1 "^$tool MADE $s\$"
    done
done

# OVMF's driver of QEMU's VGA gives no EDID: EDID then says so. With a firmware that gives one, it is decoded.
if grep -q '^The display gave no EDID\.$' <<<"$out"; then
    check 'EDID says the firmware gave no EDID, as OVMF does on QEMU' 2 '^The display gave no EDID\.$'
else
    check 'EDID decodes the display' 1 '^Maker: +[A-Z]{3}, product '
    check "EDID shows the display's timings" 1 '^  [0-9]+x[0-9]+.* at [0-9.]+ Hz, pixel clock'
    check 'EDID /D shows its bytes' 1 '^0000  00 FF FF FF FF FF FF 00'
fi
check 'MODES lists VGA mode 13h' 1 '^0013h  graphics +320x200 +40x25 +256 '
check "MODES lists the display's own mode" 1 '^0200h  native '
check 'each graphical sample ends with code 0' 8 '^DONE-[a-z]+ 0$'

# SORTDEMO's tones, from the PC speaker: the pitch of the sound recorded, by the periods of its wave.
if [ -s "$wav" ]; then
    pitch="$(python3 -I - "$wav" <<'EOF'
import sys, wave, struct
w = wave.open(sys.argv[1])
rate, width, channels = w.getframerate(), w.getsampwidth(), w.getnchannels()
data = w.readframes(w.getnframes())
fmt = {1: 'B', 2: 'h', 4: 'i'}[width]
samples = struct.unpack('<%d%s' % (len(data) // width, fmt), data)[::channels]
if width == 1: samples = [s - 128 for s in samples]
# The periods between rising crossings of the middle of the wave, those of a tone alone: under 20 ms, over 1 ms.
middle = (max(samples) + min(samples)) / 2 if samples else 0
rises = [i for i in range(1, len(samples)) if samples[i - 1] < middle <= samples[i]]
pitches = sorted(rate / (b - a) for a, b in zip(rises, rises[1:]) if rate // 1000 < b - a < rate // 50)
if pitches:
    print(f'periods={len(pitches)} low={int(pitches[len(pitches) // 20])} high={int(pitches[len(pitches) * 19 // 20])}')
else:
    print('periods=0 low=0 high=0')
EOF
)"
    if python3 -I -c "import sys; v = dict(x.split('=') for x in sys.argv[1].split()); \
                      ok = int(v['periods']) > 100 and int(v['low']) >= 100 and int(v['high']) <= 500; \
                      sys.exit(0 if ok else 1)" \
        "$pitch"; then
        pass "SORTDEMO's tones stay low ($pitch Hz)"
    else
        fail "SORTDEMO's tones stay low ($pitch Hz)"
    fi
else
    fail 'SORTDEMO sounds its tones (no sound was recorded)'
fi

check 'the end was reached' 1 'VID-END'

# Once every check has passed, the disks go and the log and the screens stay (see tests/lemu/vms/clean.sh).
if [ "$failed" -eq 0 ]; then
    rm -f "$wav"
    PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m33-video/boot.img m33-video/vars.fd
fi

exit "$failed"