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
# M33's samples of the console, the keyboard and the mouse, run without a person: KEYS, TEXTUI, FONT, TERMINAL, EDITOR,
# MOUSE and CHASER built in \DEV\SAMPLES with MAKE and with NINJA, then each run and driven.
#
# Usage: tests/lemu/m33-samples/console.sh [extra QEMU arguments...]
#
# Boots a FAT disk of the build's staged tree, with the self-hosted SDK in \DEV, the samples' sources of this tree put
# in \DEV\SAMPLES over those staged, and an AUTOEXEC.BAT that builds the seven with MAKE, deletes them, builds them
# again with NINJA (a second NINJA has nothing to do), runs each in turn, and switches off. The keys and the mouse go
# through QEMU's monitor (sendkey, mouse_move, mouse_button); the text screen is read with the kernel's debug monitor's
# "screen" command on COM1, and the graphics screens are taken with the monitor's screendump and their pixels counted.
# COM2 is joined to modem.sh, a Hayes modem on the host's side, which TERMINAL resets, dials and hangs up.
#
# Prints a line for each check, and exits with the number that failed. Its files are in
# build/<preset>/lemu/m33-console: once every check has passed, only serial.log, modem.log and screens.log stay there.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   BUILD    the build directory whose staged tree and mkimage to use: one built with the self-hosted SDK, which
#            \DEV needs (default: build/<preset>)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM, which makes the
#            builds about ten times slower
#   NAME     the VM's name (default: m33-console)
#   SHOTS    a directory to copy the graphics screens to, as PNG files (default: none)

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
here="$(dirname "$(realpath "$0")")"
preset="${PRESET:-uefi-debug}"
build="${BUILD:-$root/build/$preset}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
work="$root/build/$preset/lemu/m33-console"
vars="$work/vars.fd"
log="$work/serial.log"
modem_log="$work/modem.log"
screens="$work/screens.log"
samples=(keys textui font terminal editor mouse chaser)

if [ ! -d "$build/stage-live/DEV/BIN" ]; then
    echo "console.sh: $build has no self-hosted SDK in its staged \\DEV: set BUILD to one that has" >&2
    exit 1
fi

rm -rf "$work"
mkdir -p "$work"

# The sockets of QEMU's monitor, of COM1 and of COM2, where their paths are short enough for sockets'.
sockets="$(mktemp -d)"
monitor="$sockets/monitor.sock"
serial="$sockets/serial.sock"
com2="$sockets/com2.sock"
modem=""
trap 'rm -rf "$sockets"; [ -z "$modem" ] || kill "$modem" 2>/dev/null' EXIT
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

boot="$work/boot.img"
batch="$work/autoexec.bat"

"$build/host-tools/tools/mkimage/mkimage" disk --output "$boot" --root "$build/stage-live" --label DOS64 >/dev/null ||
    exit 1

# The samples' sources of this tree, as StageSamples.cmake names them, and the files that build them all.
for sample in "${samples[@]}"; do
    upper="${sample^^}"
    mmd -i "$boot@@1M" "::/DEV/SAMPLES/$upper" 2>/dev/null
    mcopy -o -i "$boot@@1M" "$root/sdk/samples/$sample/$sample.c" "::/DEV/SAMPLES/$upper/$upper.C"
    mcopy -o -i "$boot@@1M" "$root/sdk/samples/$sample/CMakeLists.txt" "::/DEV/SAMPLES/$upper/CMakeLists.txt"
    mdel -i "$boot@@1M" "::/DEV/SAMPLES/$upper/$upper.EXE" 2>/dev/null
done

mcopy -o -i "$boot@@1M" "$root/sdk/samples/MAKEFILE" "::/DEV/SAMPLES/MAKEFILE"
mcopy -o -i "$boot@@1M" "$root/sdk/samples/build.ninja" "::/DEV/SAMPLES/build.ninja"

targets=""
deletes=()

for sample in "${samples[@]}"; do
    targets+=" $sample/$sample.exe"
    deletes+=("DEL ${sample^^}\\${sample^^}.EXE")
done

printf '%s\r\n' 'PATH C:\DOS64' 'CALL C:\DEV\DEVVARS' 'CD \DEV\SAMPLES' 'ECHO M33-MAKE > AUX' \
    "MAKE$targets > AUX" 'ECHO M33-MAKE-END %? > AUX' "${deletes[@]}" "NINJA$targets > AUX" \
    'ECHO M33-NINJA-END %? > AUX' "NINJA$targets > AUX" 'ECHO M33-NINJA2-END %? > AUX' \
    'ECHO M33-KEYS > AUX' 'KEYS\KEYS' 'ECHO M33-KEYS-END %? > AUX' \
    'ECHO M33-TEXTUI > AUX' 'TEXTUI\TEXTUI' 'ECHO M33-TEXTUI-END %? > AUX' \
    'ECHO M33-FONT > AUX' 'FONT\FONT' 'ECHO M33-FONT-END %? > AUX' \
    'ECHO M33-COM2-BEFORE > AUX' 'MODE COM2 > AUX' \
    'ECHO M33-TERMINAL > AUX' 'TERMINAL\TERMINAL COM2 19200 /P:E /D:8 /S:2 /F:RTS' 'ECHO M33-TERMINAL-END %? > AUX' \
    'ECHO M33-COM2-AFTER > AUX' 'MODE COM2 > AUX' 'ECHO M33-COM2-DONE > AUX' \
    'ECHO M33-EDITOR > AUX' 'EDITOR\EDITOR C:\M33.TXT' 'ECHO M33-EDITOR-END %? > AUX' \
    'ECHO M33-FILE-BEGIN > AUX' 'TYPE C:\M33.TXT > AUX' 'ECHO M33-FILE-END > AUX' \
    'ECHO M33-MOUSE > AUX' 'MOUSE\MOUSE' 'ECHO M33-MOUSE-END %? > AUX' \
    'ECHO M33-CHASER > AUX' 'CHASER\CHASER' 'ECHO M33-CHASER-END %? > AUX' \
    'REBOOT /P' >"$batch"
mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT

rm -f "$log" "$screens"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-3600}" "$qemu" -name "${NAME:-m33-console}" -machine q35 $accel -m 1024 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" \
    -chardev "socket,id=com1,path=$serial,server=on,wait=off,logfile=$log" -serial chardev:com1 \
    -chardev "socket,id=com2,path=$com2,server=on,wait=off" -serial chardev:com2 \
    -device ahci,id=ahci -drive "if=none,id=boot,format=raw,file=$boot" \
    -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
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

# Waits up to <seconds> until the log has <pattern>, or the VM is gone.
wait_log()
{
    for _ in $(seq 1 $(($2 * 2))); do
        tr -d '\r' 2>/dev/null <"$log" | grep -E "$1" >/dev/null && return 0
        kill -0 "$vm" 2>/dev/null || return 1
        sleep 0.5
    done

    return 1
}

# A check that the log comes to have <pattern> within <seconds>.
expect_log()
{
    if wait_log "$2" "$3"; then pass "$1"; else fail "$1 (no \"$2\" in serial.log)"; fi
}

monitor_command()
{
    echo "$1" | socat - "UNIX-CONNECT:$monitor" >/dev/null 2>&1
}

# Sends keys to the VM, one QEMU key name each.
keys()
{
    for k in "$@"; do
        monitor_command "sendkey $k"
        sleep 0.15
    done
}

# Types <text>: letters, digits, blanks and a few signs.
type_text()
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
            !) k=shift-1 ;;
            *) echo "type_text: no key for '$c'" >&2; continue ;;
        esac

        keys "$k"
    done
}

# Moves the mouse by <dx> <dy> counts, in steps QEMU sends as separate reports.
mouse()
{
    local dx="$1" dy="$2" sx sy

    for _ in $(seq 1 10); do
        sx=$((dx / 10))
        sy=$((dy / 10))
        monitor_command "mouse_move $sx $sy"
        sleep 0.05
    done
}

# Reads the screen through the debug monitor: its rows on standard output, after its size, and in screens.log.
screen()
{
    local before

    before="$(grep -c 'screen end' "$log" 2>/dev/null)"
    printf 'screen\r' | socat - "UNIX-CONNECT:$serial" >/dev/null 2>&1

    for _ in $(seq 1 40); do
        [ "$(grep -c 'screen end' "$log" 2>/dev/null)" -gt "$before" ] && break
        sleep 0.25
    done

    tr -d '\r' <"$log" | awk '/\[monitor\] screen [0-9]+x[0-9]+ begin/ { n = 0; size = $3; delete rows; next }
        /\[monitor\] screen end/ { last = n; shown = size; for(i = 0; i < n; i++) keep[i] = rows[i]; next }
        /^\[screen\] ?/ { sub(/^\[screen\] ?/, ""); rows[n++] = $0 }
        END { print "size " shown; for(i = 0; i < last; i++) print keep[i] }' | tee -a "$screens"
    echo '----' >>"$screens"
}

# A check passes when the screen comes to show each of the patterns, read again for a few seconds until it does.
expect()
{
    local name="$1" shown missing
    shift

    for _ in $(seq 1 30); do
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

# Takes the display as <name>.ppm in the work folder, and as a PNG in SHOTS.
shot()
{
    rm -f "$work/$1.ppm"
    monitor_command "screendump $work/$1.ppm"

    for _ in $(seq 1 20); do
        [ -s "$work/$1.ppm" ] && break
        sleep 0.25
    done

    sleep 0.5
    [ -z "${SHOTS:-}" ] || { mkdir -p "$SHOTS" && magick "$work/$1.ppm" "$SHOTS/$1.png"; }
}

# Counts the pixels of <shot> near <red> <green> <blue> in the part from <left> <top> to <right> <bottom>, fractions of
# the display; prints the count and their centre's x and y, as fractions.
count()
{
    python3 -I - "$work/$1.ppm" "${@:2}" <<'EOF'
import sys
path, r, g, b, x0, y0, x1, y1 = sys.argv[1], *map(int, sys.argv[2:5]), *map(float, sys.argv[5:9])
data = open(path, 'rb').read()
fields, at = [], 0
while len(fields) < 4:
    while data[at:at + 1].isspace(): at += 1
    if data[at:at + 1] == b'#':
        at = data.index(b'\n', at)
        continue
    end = at
    while not data[end:end + 1].isspace(): end += 1
    fields.append(data[at:end]); at = end
width, height = int(fields[1]), int(fields[2])
pixels = data[at + 1:]
n = sx = sy = 0
for y in range(int(y0 * height), int(y1 * height)):
    for x in range(int(x0 * width), int(x1 * width)):
        p = (y * width + x) * 3
        if abs(pixels[p] - r) < 24 and abs(pixels[p + 1] - g) < 24 and abs(pixels[p + 2] - b) < 24:
            n += 1; sx += x; sy += y
print(n, round(sx / n / width, 3) if n else 0, round(sy / n / height, 3) if n else 0)
EOF
}

# Prints how many pixels differ between <shot> and <other> in the part from <left> <top> to <right> <bottom>.
differ()
{
    python3 -I - "$work/$1.ppm" "$work/$2.ppm" "${@:3}" <<'EOF'
import sys
def read(path):
    data = open(path, 'rb').read()
    fields, at = [], 0
    while len(fields) < 4:
        while data[at:at + 1].isspace(): at += 1
        end = at
        while not data[end:end + 1].isspace(): end += 1
        fields.append(data[at:end]); at = end
    return int(fields[1]), int(fields[2]), data[at + 1:]
w, h, a = read(sys.argv[1])
_, _, b = read(sys.argv[2])
x0, y0, x1, y1 = map(float, sys.argv[3:7])
print(sum(1 for y in range(int(y0 * h), int(y1 * h)) for x in range(int(x0 * w), int(x1 * w))
          if a[(y * w + x) * 3:(y * w + x) * 3 + 3] != b[(y * w + x) * 3:(y * w + x) * 3 + 3]))
EOF
}

# Building: MAKE, then NINJA after the programs were deleted, then NINJA again with nothing to do.
expect_log 'MAKE builds the seven samples' 'M33-MAKE-END 0' 1800
expect_log 'NINJA builds them again' 'M33-NINJA-END 0' 1800
expect_log 'a second NINJA has nothing to do' 'ninja: no work to do' 300

out="$(tr -d '\r' <"$log")"
built=0

for sample in "${samples[@]}"; do
    grep -q "clang -O2 -Wall *$sample/$sample.c -o $sample/$sample.exe" <<<"$out" && built=$((built + 1))
done

if [ "$built" = ${#samples[@]} ]; then pass "MAKE ran clang on each"; else fail "MAKE ran clang on $built of 7"; fi

if grep -Eq '(warning|error):' <<<"$out"; then
    fail 'they build without warnings'
else
    pass 'they build without warnings'
fi

# KEYS: a key's press and release, with its scan code, key word and character; Shift's state; Esc twice ends.
wait_log 'M33-KEYS$' 300
expect 'KEYS starts' 'Press keys, and Esc twice to end' 'Time +Key +Event'
keys a
expect 'a key is pressed and released' '1E +pressed +1E61 +a' '1E +released'
keys shift-b
expect 'Shift is in the shift state' '30 +pressed +3042 +B +LShift' '2A +pressed'
keys right
expect 'an E0 key has its prefix' 'E0 4D +pressed'
keys esc esc
expect_log 'Esc twice ends KEYS' 'M33-KEYS-END 0' 30

# TEXTUI: its four screens, a key each.
expect 'TEXTUI shows the 16 backgrounds' 'The 16 foreground colours on the 16 backgrounds' 'Press a key for a window'
keys spc
expect 'a window scrolls, and the cursor is a block' 'Line 30 of the scrolling window' 'The cursor is a block now'
keys spc
expect 'the screen has 43 rows' '^size 80x43' '43 rows: this is the last one'
keys spc
expect 'and 50' '^size 80x50' '50 rows: this is the last one'
keys spc
expect_log 'TEXTUI ends' 'M33-TEXTUI-END 0' 30
expect 'the screen is put back at 25 rows' '^size 80x25'

# FONT: the original font, a bold one of its own, characters redrawn into a picture, the original back.
expect 'FONT shows the font as it was' 'FONT: the font as it was'
shot font-original
keys spc
expect 'its bold font is loaded' 'FONT: a bold font of its own'
shot font-bold
keys spc
expect 'characters are redrawn' 'FONT: 8 characters redrawn'
shot font-picture
keys spc
expect 'the original is put back' 'FONT: the original font, put back'
shot font-restored

# The character grid's part of the display: rows 2 to 17, columns 4 to 35.
grid=(0.05 0.08 0.45 0.72)
bold="$(differ font-original font-bold "${grid[@]}")"
restored="$(differ font-original font-restored "${grid[@]}")"
picture="$(differ font-bold font-picture 0.62 0.2 0.68 0.32)"

if [ "${bold:-0}" -gt 1000 ]; then pass "the bold font changes the characters ($bold pixels)"; else
    fail "the bold font changes the characters ($bold pixels)"; fi

if [ "${picture:-0}" -gt 50 ]; then pass "the picture is drawn into its characters ($picture pixels)"; else
    fail "the picture is drawn into its characters ($picture pixels)"; fi

if [ "${restored:-1}" = 0 ]; then pass 'the original font is the one there was'; else
    fail "the original font is the one there was ($restored pixels differ)"; fi

keys spc
expect_log 'FONT ends' 'M33-FONT-END 0' 30

# The modem on COM2's other end, joined only now: the firmware writes to every serial port as it starts.
socat "UNIX-CONNECT:$com2" "EXEC:bash $here/modem.sh $modem_log" &
modem=$!

# TERMINAL on COM2: its settings on the status row, the modem reset and dialled, data both ways, a break, a faster
# speed, and the modem hung up.
expect 'TERMINAL sets the port up' 'COM2 19200 E82 RTS/CTS \| DCD CTS DSR ri \| Echo off' 'Alt\+D Dial'
keys alt-i
expect 'Alt+I resets the modem' '^ATZ' '^OK'
keys alt-d
expect 'Alt+D asks for a number' 'Number to dial:'
type_text 5551234
keys ret
expect 'the modem dials and connects' '^ATDT5551234' '^CONNECT 19200' 'Welcome to the M33 host, number 5551234\.'
type_text 'Hello from DOS64'
keys ret
expect 'what is typed goes out, and comes back' '^Hello from DOS64'
keys alt-b
sleep 1
keys alt-s
expect 'Alt+S changes the speed' 'COM2 38400 E82'
keys alt-h
expect 'Alt+H hangs up' '^ATH0' '^OK'
keys alt-x
expect_log 'TERMINAL ends' 'M33-TERMINAL-END 0' 30
wait_log 'M33-COM2-DONE' 30
out="$(tr -d '\r' <"$log")"
port_before="$(sed -n '/^M33-COM2-BEFORE/,/^M33-TERMINAL$/p' <<<"$out" | sed '1d;$d')"
port_after="$(sed -n '/^M33-COM2-AFTER/,/^M33-COM2-DONE/p' <<<"$out" | sed '1d;$d')"

if [ -n "$port_before" ] && [ "$port_before" = "$port_after" ] && grep -q 'Baud=' <<<"$port_after"; then
    pass 'TERMINAL puts the port back as it was'
else
    fail 'TERMINAL puts the port back as it was'
fi

sent="$(cat "$modem_log" 2>/dev/null | tr '\r' '|')"

for what in 'ATZ|' 'ATDT5551234|' 'Hello from DOS64|' '+++' 'ATH0|'; do
    if grep -qF -- "$what" <<<"$sent"; then pass "the modem received $what"; else fail "the modem received $what"; fi
done

# EDITOR: a new file typed, a line edited, the cursor placed by the mouse, saved with F2.
expect 'EDITOR opens a new file' 'EDITOR +C:\\M33\.TXT +Line 1 ' 'A new file\.'
type_text 'Hello from EDITOR'
keys ret
type_text 'second line'
keys ret
type_text 'third'
expect 'the text is typed' '^Hello from EDITOR' '^second line' '^third' 'Line 3 +Col 6 +INS \*'
keys ctrl-home
type_text 'The '
keys up down end
expect 'keys move and insert' '^The Hello from EDITOR' 'Line 2 +Col 12 '
# The mouse far down and right stops at the window's last row and column: a click there puts the cursor at the
# end of the last line's 80 columns.
mouse 3000 3000
monitor_command 'mouse_button 1'
sleep 0.3
monitor_command 'mouse_button 0'
expect 'a click puts the cursor where the mouse is' 'Line 3 +Col 80 '
type_text '!'
keys f2
expect 'F2 saves the file' 'Saved 3 lines\.'
keys esc
expect_log 'EDITOR ends' 'M33-EDITOR-END 0' 30
expect_log 'the file has the text' 'M33-FILE-BEGIN' 30
wait_log 'M33-FILE-END' 30
file="$(tr -d '\r' <"$log" | sed -n '/^M33-FILE-BEGIN/,/^M33-FILE-END/p')"

if grep -q '^The Hello from EDITOR$' <<<"$file" && grep -q '^second line$' <<<"$file" &&
    grep -Eq '^third {74}!$' <<<"$file"; then
    pass 'the saved file has the three lines'
else
    fail 'the saved file has the three lines'
fi

# MOUSE: its movement, buttons, handler, speed and text cursors, then its graphics mode, drawn in with the left button.
expect 'MOUSE starts' 'MOUSE: move it' 'Driver [0-9a-f]+\.[0-9]+; mice: [1-9]'
mouse 200 100
monitor_command 'mouse_button 1'
sleep 0.3
monitor_command 'mouse_button 0'
expect 'the mouse moves and clicks' 'The mouse moved [1-9][0-9]* mickeys across and [1-9][0-9]* down' \
    'The handler saw [1-9][0-9]* moves and 1 clicks'
keys shift-equal
expect 'the speed goes up' 'Speed 60 of 100'
keys minus minus
expect 'and down' 'Speed 40 of 100'
keys c
expect 'C changes the text cursor' 'Text cursor: software, a yellow triangle'
keys c
expect 'to the hardware one' 'Text cursor: hardware'
keys g
sleep 1
shot mouse-graphics
monitor_command 'mouse_button 1'
mouse 300 0
mouse 0 200
monitor_command 'mouse_button 0'
sleep 0.5
shot mouse-drawn
drawn="$(count mouse-drawn 255 255 85 0 0.05 1 1)"

if [ "${drawn%% *}" -gt 50 ]; then pass "the left button draws in the graphics mode (${drawn%% *} pixels)"; else
    fail "the left button draws in the graphics mode (${drawn%% *} pixels)"; fi

keys spc
expect 'a key brings the text screen back' 'MOUSE: move it'
keys esc
expect_log 'Esc ends MOUSE' 'M33-MOUSE-END 0' 30

# CHASER: the cat runs to the mouse, left then right, sits by it, then falls asleep.
wait_log 'M33-CHASER$' 30
sleep 2
mouse -3000 0
sleep 4
shot chaser-left
mouse 3000 0
sleep 4
shot chaser-right
left="$(count chaser-left 255 145 32 0 0.08 1 1)"
right="$(count chaser-right 255 145 32 0 0.08 1 1)"
read -r left_count left_x _ <<<"$left"
read -r right_count right_x _ <<<"$right"

if [ "${left_count:-0}" -gt 20 ] && [ "${right_count:-0}" -gt 20 ]; then pass 'CHASER draws the cat'; else
    fail "CHASER draws the cat ($left, $right)"; fi

if python3 -I -c "import sys; sys.exit(not (float('${left_x:-1}') < 0.25 and float('${right_x:-0}') > 0.75))"; then
    pass "the cat chases the mouse to the left and to the right ($left_x, $right_x)"
else
    fail "the cat chases the mouse to the left and to the right ($left_x, $right_x)"
fi

# Its second row says so once the cat sleeps: from column 14 of 40, in the rows from pixel 8 to 16 of 200.
sleep 4
shot chaser-asleep
asleep="$(differ chaser-right chaser-asleep 0.35 0.04 1 0.08)"

if [ "${asleep:-0}" -gt 20 ]; then pass 'the cat falls asleep by a mouse that stays still'; else
    fail 'the cat falls asleep by a mouse that stays still'; fi

keys spc
expect_log 'a key ends CHASER' 'M33-CHASER-END 0' 30

wait "$vm"
out="$(tr -d '\r' <"$log")"

if grep -Eq 'Exception [0-9A-F]{2}|panic|PANIC' <<<"$out"; then fail 'nothing faults'; else pass 'nothing faults'; fi

# Once every check has passed, the disks go and the logs stay (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m33-console

exit "$failed"