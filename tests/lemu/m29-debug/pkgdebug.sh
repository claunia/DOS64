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
# M29's debug packages in PKG, run without a person: repositories of debug packages, installing the one matching the
# installed package's version, upgrading and removing debug packages with their packages.
#
# Usage: tests/lemu/m29-debug/pkgdebug.sh [extra QEMU arguments...]
#
# Makes, with mkpkg, two small packages, TESTPKG and OTHER, in versions 1.0 and 1.1, and their debug packages,
# TESTPKG-DBG and OTHER-DBG, each needing its package at exactly its version, with a file in \DOS64\SYMBOLS. A second
# disk, D:, holds four repositories, signed by a test key whose public half goes in C:\DOS64\PKGKEYS: REPO1 with the
# packages 1.0, REPO2 with them in 1.1, DBG1 with TESTPKG-DBG and OTHER-DBG 1.0, and DBG2 with TESTPKG-DBG 1.1 alone.
# AUTOEXEC.BAT adds REPO1, and DBG2 then DBG1 with /DEBUG; checks that the debug packages are never offered; installs
# the packages, then with /DEBUG their debug packages of version 1.0, though DBG2, listed first, has a newer one; swaps
# REPO1 for REPO2 and upgrades: TESTPKG-DBG follows TESTPKG to 1.1, and OTHER-DBG, which no repository has in 1.1, goes;
# then removes TESTPKG, which takes TESTPKG-DBG with it. Prints the log between PKG-BEGIN and PKG-END, then a line for
# each check, and exits with the number that failed.
# Its files are in build/<preset>/lemu/m29-pkgdebug: once every check has passed, only serial.log stays there.
#
# Environment:
#   PRESET   build preset whose images to use (default: uefi-debug)
#   QEMU     the QEMU to run (default: $LEMU_QEMU, else qemu-system-x86_64)
#   ACCEL    its accelerator's arguments (default: -accel kvm -cpu host); "-accel tcg" without KVM

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-${LEMU_QEMU:-qemu-system-x86_64}}"
accel="${ACCEL:--accel kvm -cpu host}"
build="$root/build/$preset"
mkpkg="$build/host-tools/tools/mkpkg/mkpkg"
state="$build/lemu"
work="$state/m29-pkgdebug"
vars="$work/vars.fd"
log="$work/serial.log"

rm -rf "$work"
mkdir -p "$work"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"

# ----- The packages and their repositories

# A package's definition: <file> <name> <path> [depends].
definition()
{
    {
        printf '[Package]\nName=%s\nTitle=%s, for testing debug packages\nDescription=%s\nGroup=Development\n' \
            "$2" "$2" "A package of the M29 scenario"
        [ -z "${4:-}" ] || printf 'Depends=%s\n' "$4"
        printf '[Paths]\n%s\n[Licenses]\nDOS64 = GPL-3.0-or-later : LICENSE\n' "$3"
    } >"$1"
}

# Builds the four packages of version <version> into <work>/<version>, the debug files under a GUID of <guid>.
build_version()
{
    local version="$1" guid="$2" out="$work/$1"

    mkdir -p "$out/stage/TESTPKG" "$out/stage/OTHER" "$out/definitions" "$out/packages" \
        "$out/stage/DOS64/SYMBOLS/TESTPKG.EXE/${guid}1" "$out/stage/DOS64/SYMBOLS/OTHER.EXE/${guid}1"
    echo "TESTPKG $version" >"$out/stage/TESTPKG/TESTPKG.TXT"
    echo "OTHER $version" >"$out/stage/OTHER/OTHER.TXT"
    echo "TESTPKG $version's debug file" >"$out/stage/DOS64/SYMBOLS/TESTPKG.EXE/${guid}1/TESTPKG.DBG"
    echo "OTHER $version's debug file" >"$out/stage/DOS64/SYMBOLS/OTHER.EXE/${guid}1/OTHER.DBG"
    definition "$out/definitions/TESTPKG.INI" TESTPKG TESTPKG
    definition "$out/definitions/OTHER.INI" OTHER OTHER
    definition "$out/definitions/TESTPKG-DBG.INI" TESTPKG-DBG 'DOS64\SYMBOLS\TESTPKG.EXE' "TESTPKG = $version"
    definition "$out/definitions/OTHER-DBG.INI" OTHER-DBG 'DOS64\SYMBOLS\OTHER.EXE' "OTHER = $version"
    "$mkpkg" build --root "$out/stage" --definitions "$out/definitions" --source-root "$root" --version "$version" \
        --output "$out/packages" >/dev/null || exit 1
}

if [ ! -x "$mkpkg" ]; then
    echo "pkgdebug.sh: build the images of the $preset preset first" >&2
    exit 1
fi

build_version 1.0 0000000000000000000000000000AAAA
build_version 1.1 0000000000000000000000000000BBBB

"$mkpkg" key --private "$work/test.pem" --public "$work/test-public.pem" >/dev/null || exit 1

repositories="$work/repositories"

mkdir -p "$repositories"/{REPO1,REPO2,DBG1,DBG2}
cp "$work"/1.0/packages/{TESTPKG,OTHER}.PKG "$repositories/REPO1"
cp "$work"/1.1/packages/{TESTPKG,OTHER}.PKG "$repositories/REPO2"
cp "$work"/1.0/packages/{TESTPKG-DBG,OTHER-DBG}.PKG "$repositories/DBG1"
cp "$work"/1.1/packages/TESTPKG-DBG.PKG "$repositories/DBG2"

for r in REPO1 REPO2 DBG1 DBG2; do
    "$mkpkg" index --directory "$repositories/$r" --title "$r" --key "$work/test.pem" >/dev/null || exit 1
done

repo="$work/repo.img"

truncate -s 32M "$repo"
echo 'start=2048, type=6' | sfdisk -q "$repo"
mformat -i "$repo@@1M" -T 63488 -h 16 -s 63 -v REPOS ::
mcopy -s -i "$repo@@1M" "$repositories"/* ::/

# ----- The boot disk

boot="$work/boot.img"
batch="$work/autoexec.bat"

PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" >/dev/null || exit 1

# Each step's output goes to COM1, after a line naming it, and its exit code after it.
steps=(
    'PKG REPO ADD R1 D:\REPO1'
    'PKG REPO ADD /DEBUG DBG2 D:\DBG2'
    'PKG REPO ADD /DEBUG DBG1 D:\DBG1'
    'TYPE C:\DOS64\PKG.INI'
    'PKG REPO LIST'
    'PKG UPDATE'
    'PKG LIST /AVAILABLE'
    'PKG SEARCH TESTPKG'
    'PKG INSTALL TESTPKG-DBG /Y'
    'PKG INSTALL /DEBUG TESTPKG /Y'
    'PKG INSTALL TESTPKG OTHER /Y'
    'PKG INSTALL /DEBUG TESTPKG OTHER-DBG /Y'
    'PKG INSTALL /DEBUG TESTPKG /Y'
    'PKG LIST'
    'DIR /S /B C:\DOS64\SYMBOLS'
    'PKG REPO REMOVE R1'
    'PKG REPO ADD R2 D:\REPO2'
    'PKG UPGRADE /Y'
    'PKG LIST'
    'PKG REMOVE TESTPKG /Y'
    'PKG LIST'
    'DIR /B /S C:\DOS64\SYMBOLS'
)

{
    printf '%s\r\n' 'PATH C:\DOS64' 'ECHO PKG-BEGIN > AUX'

    for step in "${steps[@]}"; do
        printf '%s\r\n' "ECHO == $step > AUX" "$step > AUX" 'ECHO EXIT %? > AUX'
    done

    printf '%s\r\n' 'ECHO PKG-END > AUX' 'REBOOT /P'
} >"$batch"

mcopy -o -i "$boot@@1M" "$batch" ::/AUTOEXEC.BAT
mmd -i "$boot@@1M" ::/DOS64/PKGKEYS 2>/dev/null
mcopy -o -i "$boot@@1M" "$work/test-public.pem" ::/DOS64/PKGKEYS/TEST.PEM

rm -f "$log"
# shellcheck disable=SC2086
timeout "${TIMEOUT:-300}" "$qemu" -name m29-pkgdebug -machine q35 $accel -m 512 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -serial null -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -drive "if=none,id=repo,format=raw,file=$repo" -device ide-hd,drive=repo,bus=ahci.2 "$@"

out="$(tr -d '\r' <"$log")"
sed -n '/PKG-BEGIN/,/PKG-END/p' <<<"$out"

failed=0

# The output of the step named <step>, up to the next one.
step()
{
    STEP="== $1" awk '$0 == ENVIRON["STEP"] { on = 1; next } /^== / { on = 0 } /^PKG-END/ { on = 0 } on' <<<"$out"
}

# A check passes when <pattern> is found in the output of <step>.
check()
{
    if step "$2" | grep -E "$3" >/dev/null; then
        echo "PASS: $1"
    else
        echo "FAIL: $1"
        failed=$((failed + 1))
    fi
}

# A check passes when <pattern> is not found in the output of <step>.
none()
{
    if step "$2" | grep -E "$3" >/dev/null; then
        echo "FAIL: $1"
        failed=$((failed + 1))
    else
        echo "PASS: $1"
    fi
}

check 'the debug repositories are added' 'PKG REPO ADD /DEBUG DBG1 D:\DBG1' '^EXIT 0$'
check 'PKG.INI lists them apart' 'TYPE C:\DOS64\PKG.INI' '^\[Debug repositories\]$'
check 'REPO LIST says DBG1 is of debug packages' 'PKG REPO LIST' '^DBG1 +D:\\DBG1 +signed, debug packages$'
check 'REPO LIST says R1 is not' 'PKG REPO LIST' '^R1 +D:\\REPO1 +signed$'
check 'UPDATE counts DBG2'"'"'s debug packages' 'PKG UPDATE' '^DBG2 +1 debug packages, signed$'
check 'LIST /AVAILABLE offers TESTPKG' 'PKG LIST /AVAILABLE' '^TESTPKG +1\.0 '
none 'but none of the debug packages' 'PKG LIST /AVAILABLE' '-DBG'
check 'SEARCH finds TESTPKG' 'PKG SEARCH TESTPKG' '^TESTPKG +1\.0 '
none 'but not TESTPKG-DBG' 'PKG SEARCH TESTPKG' 'TESTPKG-DBG'
check 'INSTALL of a debug package by name points to /DEBUG' 'PKG INSTALL TESTPKG-DBG /Y' \
    '^TESTPKG-DBG is a debug package: PKG INSTALL /DEBUG TESTPKG installs it$'
check 'INSTALL /DEBUG of a package not installed fails' 'PKG INSTALL /DEBUG TESTPKG /Y' \
    '^TESTPKG is not installed: install it first, then its debug package$'
check 'the packages install' 'PKG INSTALL TESTPKG OTHER /Y' '^EXIT 0$'
check 'INSTALL /DEBUG takes TESTPKG-DBG 1.0, not the newer 1.1' 'PKG INSTALL /DEBUG TESTPKG OTHER-DBG /Y' \
    'Installing TESTPKG-DBG 1\.0: done$'
check 'and OTHER-DBG named as the debug package' 'PKG INSTALL /DEBUG TESTPKG OTHER-DBG /Y' \
    'Installing OTHER-DBG 1\.0: done$'
check 'again, it is installed already' 'PKG INSTALL /DEBUG TESTPKG /Y' '^TESTPKG-DBG 1\.0 is installed already$'
check 'its debug file is in the symbol tree' 'DIR /S /B C:\DOS64\SYMBOLS' \
    'TESTPKG\.EXE\\0000000000000000000000000000AAAA1\\TESTPKG\.DBG$'
check 'UPGRADE lists TESTPKG-DBG with TESTPKG' 'PKG UPGRADE /Y' '^  TESTPKG-DBG +1\.1 .*upgrades 1\.0'
check 'and OTHER-DBG to remove' 'PKG UPGRADE /Y' '^  OTHER-DBG$'
check 'TESTPKG-DBG is upgraded' 'PKG UPGRADE /Y' 'Upgrading TESTPKG-DBG 1\.1: done$'
check 'OTHER-DBG is removed' 'PKG UPGRADE /Y' '^Removing OTHER-DBG: done$'
check 'the upgrade succeeds' 'PKG UPGRADE /Y' '^EXIT 0$'
check 'REMOVE takes TESTPKG-DBG first' 'PKG REMOVE TESTPKG /Y' '^Packages to remove: TESTPKG-DBG TESTPKG$'
check 'and removes both' 'PKG REMOVE TESTPKG /Y' '^Removing TESTPKG: done$'
check 'OTHER 1.1 stays' 'PKG REMOVE TESTPKG /Y' '^EXIT 0$'
none 'TESTPKG-DBG'"'"'s files are gone' 'DIR /B /S C:\DOS64\SYMBOLS' 'TESTPKG'

if grep -Eq 'Exception [0-9A-F]{2}|panic|PANIC' <<<"$out"; then
    echo "FAIL: nothing faults"
    failed=$((failed + 1))
else
    echo "PASS: nothing faults"
fi

# The last listing, after the removal: OTHER 1.1 alone of the scenario's.
last="$(sed -n '/^== PKG REMOVE TESTPKG/,/^PKG-END/p' <<<"$out" | sed -n '/^== PKG LIST$/,/^EXIT/p')"

if grep -Eq '^OTHER +1\.1 ' <<<"$last" && ! grep -Eq 'TESTPKG|-DBG' <<<"$last"; then
    echo "PASS: PKG LIST shows OTHER 1.1 and neither TESTPKG nor a debug package"
else
    echo "FAIL: PKG LIST shows OTHER 1.1 and neither TESTPKG nor a debug package"
    failed=$((failed + 1))
fi

# Once every check has passed, the disks go and the log stays (see tests/lemu/vms/clean.sh).
[ "$failed" -ne 0 ] || PRESET="$preset" "$root/tests/lemu/vms/clean.sh" m29-pkgdebug

exit "$failed"