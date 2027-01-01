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
# The check of CMake's C++ on DOS64 (D549), with no settings: a project of C++ alone, the HELLOCPP sample, and one of C
# and C++20 with a library and a DLL, whose policies have CMake scan for modules where it can, configured, built and run
# with ninja, and the second with GNU make too; the first again with the compiler named in CXX, and in
# CMAKE_CXX_COMPILER; a project that enables C++ after C; and CMake's lists of paths with drives.
#
# Usage: tests/lemu/m14-sdk/cmake-cxx.sh
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh. AUTOEXEC.BAT does it all, its output sent to COM1, and
# switches off; then the host checks the log. Prints PASS or FAIL and returns 0 or 1. After a pass the disk in
# build/<preset>/lemu is deleted; the log, m14-cmake-cxx.log, stays.
#
# Environment: PRESET (default uefi-debug); QEMU, LEMU's qemu-system-x86_64 (default
# ~/Development/lemu/build-x86_64/qemu-system-x86_64); ACCEL (default -accel kvm -cpu host when /dev/kvm can be opened,
# else -accel tcg); TIMEOUT in seconds (default 7200).

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
state="$root/build/$preset/lemu"
name="m14-cmake-cxx"
boot="$state/$name.img"
vars="$state/$name-vars.fd"
log="$state/$name.log"
files="$state/$name"

if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then
    accel="${ACCEL:--accel kvm -cpu host}"
else
    accel="${ACCEL:--accel tcg}"
fi

mkdir -p "$state"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" --size 2048 >/dev/null || exit 1

rm -rf "$files"
mkdir -p "$files"/{ONE,TWO,LATE}

# C++ alone.
cp "$root/sdk/samples/hellocpp/hellocpp.cpp" "$files/ONE/"
printf '%s\r\n' 'cmake_minimum_required(VERSION 3.25)' 'project(one LANGUAGES CXX)' \
    'add_executable(one hellocpp.cpp)' >"$files/ONE/CMakeLists.txt"

# C and C++20, with CMake 3.28's policies, which scan C++20 for modules.
printf '%s\r\n' 'cmake_minimum_required(VERSION 3.28)' 'project(two)' 'set(CMAKE_CXX_STANDARD 20)' \
    'set(CMAKE_CXX_STANDARD_REQUIRED ON)' 'add_library(part STATIC part.c)' 'add_library(shared SHARED shared.cpp)' \
    'add_executable(two two.cpp)' 'target_link_libraries(two part shared)' >"$files/TWO/CMakeLists.txt"
printf '%s\r\n' 'int part(void)' '{' '    return 40;' '}' >"$files/TWO/part.c"
printf '%s\r\n' '#include <string>' '__declspec(dllexport) int shared(const std::string &text)' '{' \
    '    return static_cast<int>(text.size());' '}' >"$files/TWO/shared.cpp"
printf '%s\r\n' '#include <iostream>' '#include <ranges>' '#include <string>' '#include <vector>' \
    'extern "C" int part(void);' '__declspec(dllimport) int shared(const std::string &text);' 'int main()' '{' \
    '    std::vector<int> numbers{1, 2, 3, 4};' '    int              even = 0;' \
    '    for(int n : numbers | std::views::filter([](int i) { return i % 2 == 0; })) even += n;' \
    '    std::cout << "two: " << part() + shared("ab") << ", " << even << ", C++ " << __cplusplus << "\n";' '}' \
    >"$files/TWO/two.cpp"

# C++ enabled after C.
cp "$root/sdk/samples/hellocpp/hellocpp.cpp" "$files/LATE/"
printf '%s\r\n' 'cmake_minimum_required(VERSION 3.25)' 'project(late C)' 'enable_language(CXX)' \
    'add_executable(late hellocpp.cpp)' >"$files/LATE/CMakeLists.txt"

# Paths with drives, and lists of them.
printf '%s\r\n' 'cmake_path(CONVERT "C:/A;D:/B" TO_CMAKE_PATH_LIST list)' 'message("list: ${list}")' \
    'file(TO_CMAKE_PATH "C:\\A;D:\\B" list)' 'message("file: ${list}")' \
    'cmake_path(CONVERT "C:/A;D:/B" TO_NATIVE_PATH_LIST list)' 'message("native: ${list}")' \
    'set(path C:/A)' 'cmake_path(IS_ABSOLUTE path yes)' \
    'message("absolute: ${yes}")' >"$files/PATHS.CMK"

printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'CALL C:\DEV\DEVVARS' \
    'ECHO CXX-ONE > AUX' 'CD C:\CXX\ONE' 'CMAKE -G Ninja -B B >& AUX' 'NINJA -C B >& AUX' 'B\ONE > AUX' \
    'NINJA -C B >& AUX' \
    'ECHO CXX-TWO > AUX' 'CD C:\CXX\TWO' 'CMAKE -G Ninja -B B >& AUX' 'NINJA -C B >& AUX' 'B\TWO > AUX' \
    'ECHO CXX-MAKE > AUX' 'CMAKE -G "Unix Makefiles" -B M >& AUX' 'MAKE -C M >& AUX' 'M\TWO > AUX' \
    'ECHO CXX-LATE > AUX' 'CD C:\CXX\LATE' 'CMAKE -G Ninja -B B >& AUX' 'NINJA -C B >& AUX' 'B\LATE > AUX' \
    'ECHO CXX-NAMED > AUX' 'CD C:\CXX\ONE' 'SET CXX=clang --driver-mode=g++' 'CMAKE -G Ninja -B N >& AUX' \
    'NINJA -C N >& AUX' 'N\ONE > AUX' \
    'SET CXX=' 'ECHO CXX-CACHED > AUX' \
    'CMAKE -G Ninja -DCMAKE_CXX_COMPILER=C:/DEV/BIN/CLANG.EXE -DCMAKE_CXX_COMPILER_ARG1=--driver-mode=g++ -B D >& AUX' \
    'NINJA -C D >& AUX' 'D\ONE > AUX' 'ECHO CXX-PATHS > AUX' 'CMAKE -P C:\CXX\PATHS.CMK >& AUX' \
    'ECHO CXX-END > AUX' 'REBOOT /P' >"$files/AUTOEXEC.BAT"
mcopy -o -Q -i "$boot@@1M" "$files/AUTOEXEC.BAT" ::/AUTOEXEC.BAT || exit 1
mmd -i "$boot@@1M" ::/CXX
mcopy -s -o -Q -i "$boot@@1M" "$files/ONE" "$files/TWO" "$files/LATE" "$files/PATHS.CMK" ::/CXX || exit 1
rm -f "$log"

# shellcheck disable=SC2086
timeout "${TIMEOUT:-7200}" "$qemu" -name "dos64-$name" -machine q35 $accel -m 2048 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0

failures=0

check() # <what> <first mark> <last mark> <pattern>
{
    # Not grep -q, which ends at the first match: what writes to it then fails, and with pipefail so does the check.
    if tr -d '\r' <"$log" | sed -n "/^$2/,/^$3/p" | grep -E "$4" >/dev/null; then
        echo "ok   $1"
    else
        echo "FAIL $1"
        failures=$((failures + 1))
    fi
}

check "CMake finds clang for C++" CXX-ONE CXX-TWO '^-- The CXX compiler identification is Clang'
check "and its ABI" CXX-ONE CXX-TWO '^-- Detecting CXX compiler ABI info - done'
check "a C++ program built with ninja runs" CXX-ONE CXX-TWO '^Caught: '
check "and is built once" CXX-ONE CXX-TWO '^ninja: no work to do'
check "C and C++20, with a library and a DLL" CXX-TWO CXX-MAKE '^two: 42, 6, C\+\+ 202002'
check "the same with GNU make" CXX-MAKE CXX-LATE '^two: 42, 6, C\+\+ 202002'
check "C++ enabled after C" CXX-LATE CXX-NAMED '^Caught: '
check "the compiler named in CXX" CXX-NAMED CXX-CACHED '^Caught: '
check "and in CMAKE_CXX_COMPILER, with its drive" CXX-CACHED CXX-PATHS '^Caught: '
check "lists of paths with drives" CXX-PATHS CXX-END '^list: C:/A;D:/B'
check "and those of file()" CXX-PATHS CXX-END '^file: C:/A;D:/B'
check "and DOS's" CXX-PATHS CXX-END '^native: C:.A;D:.B'
check "a path with a drive is absolute" CXX-PATHS CXX-END '^absolute: ON'

if [ "$failures" -ne 0 ]; then
    echo "FAIL: $failures checks; see $log"
    exit 1
fi

rm -rf "$boot" "$vars" "$files"
echo "PASS"