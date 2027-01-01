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
# The check of the SDK's optional libraries, each in a package of its own: LIBBZ2 used, removed and installed again
# with PKG, programs built with it on DOS64 by clang and by CMake, its debug package showing its source's lines in
# DEBUG, and SETUP installing it, or leaving it out with the SDK; and ZLIB-NG, LIBLZMA,
# LIBLZ4, LIBLZO, BROTLI, PCRE2, EXPAT, CJSON, INIH, PDCURSES,
# LIBPNG, LIBJPEG, LIBSQLITE, LIBXML2, LIBARCHIVE and MINIZIP, which need
# LIBBZ2, used by programs built the same ways. libpng's, libjpeg-turbo's, libxml2's, cJSON's and inih's own tests are run on their
# documents, SQLite's speedtest1 checks its results, and its shell, the SQLITE package's, is used on files.
# CMake's own libarchive, which has DOS64's sources of the SDK's, makes and extracts archives too, with "cmake -E tar"
# and CPack.
#
# Usage: tests/lemu/sdk-libraries/run.sh
#
# Boots a FAT disk of DOS64 made by tests/lemu/vms/make-disk.sh, with every package installed and the repository in
# \PACKAGES, beside two blank disks that SETUP installs on. AUTOEXEC.BAT does it all, its output sent to COM1, and
# switches off. Then the host checks the log and, with mtools, what SETUP put on the two disks. Prints PASS or FAIL and
# returns 0 or 1. After a pass the disks in build/<preset>/lemu are deleted; the log, sdk-libraries.log, stays.
#
# Environment: PRESET (default uefi-debug); QEMU, LEMU's qemu-system-x86_64 (default
# ~/Development/lemu/build-x86_64/qemu-system-x86_64); ACCEL (default -accel kvm -cpu host when /dev/kvm can be opened,
# else -accel tcg); TIMEOUT in seconds (default 7200).

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
state="$root/build/$preset/lemu"
name="sdk-libraries"
boot="$state/$name.img"
vars="$state/$name-vars.fd"
log="$state/$name.log"

if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then
    accel="${ACCEL:--accel kvm -cpu host}"
else
    accel="${ACCEL:--accel tcg}"
fi

mkdir -p "$state"
cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$vars"
PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$boot" --size 2048 >/dev/null || exit 1
mcopy -s -o -Q -i "$boot@@1M" "$root/build/$preset/stage-repository" ::/PACKAGES || exit 1
mcopy -s -o -Q -i "$boot@@1M" "$root/build/$preset/packages-debug" ::/DBGPKG || exit 1
mmd -i "$boot@@1M" ::/XML2
mcopy -s -o -Q -i "$boot@@1M" "$root/third_party/libxml2/test" "$root/third_party/libxml2/result" ::/XML2 || exit 1
mmd -i "$boot@@1M" ::/PNG
mcopy -s -o -Q -i "$boot@@1M" "$root/third_party/libpng/contrib/pngsuite" "$root/third_party/libpng/contrib/testpngs" \
    "$root/third_party/libpng/pngtest.png" ::/PNG || exit 1
# libjpeg-turbo's tests of its tools, as the build of the tools lists them, and the MD5 sums of what they write.
mmd -i "$boot@@1M" ::/JPEG ::/JPEG/IMAGES
mcopy -o -Q -i "$boot@@1M" "$root"/third_party/libjpeg-turbo/testimages/* ::/JPEG/IMAGES || exit 1
python3 -I "$root/tests/lemu/sdk-libraries/jpeg-tests.py" "$root/build/$preset/sdk/programs/jpegsuite" \
    "$state/$name-jpeg.bat" "$state/$name-jpeg.sums" || exit 1
mcopy -o -Q -i "$boot@@1M" "$state/$name-jpeg.bat" ::/JPEG/JT.BAT || exit 1
mmd -i "$boot@@1M" ::/CJSON
mcopy -s -o -Q -i "$boot@@1M" "$root/third_party/cjson/tests/inputs" "$root/third_party/cjson/tests/json-patch-tests" \
    ::/CJSON || exit 1
mmd -i "$boot@@1M" ::/INIH
mcopy -s -o -Q -i "$boot@@1M" "$root/third_party/inih/tests" "$root/third_party/inih/examples" ::/INIH || exit 1
# What DOS64's programs write ends its lines in CR LF, and so must the baselines they are compared with.
for file in "$root"/third_party/inih/tests/baseline_*.txt "$root"/third_party/inih/examples/cpptest*.txt; do
    # Not mcopy -t, which ends the file with a Ctrl-Z.
    sed 's/$/\r/' "$file" >"$state/$name-baseline.txt"
    mcopy -o -Q -i "$boot@@1M" "$state/$name-baseline.txt" \
        "::/INIH/$(basename "$(dirname "$file")")/$(basename "$file")" || exit 1
done
rm -f "$state/$name-baseline.txt"

for disk in with without; do
    rm -f "$state/$name-$disk.img"
    truncate -s 2G "$state/$name-$disk.img"
done

printf '%s\r\n' 'cmake_minimum_required(VERSION 3.25)' 'project(bz C CXX)' 'find_package(BZip2 REQUIRED)' \
    'add_executable(bz bz2test.c)' 'target_link_libraries(bz BZip2::BZip2)' \
    'find_package(zlib-ng REQUIRED)' 'find_package(ZLIB REQUIRED)' 'add_executable(zng zngtest.c)' \
    'target_link_libraries(zng zlib-ng::zlib ZLIB::ZLIB)' 'find_package(minizip REQUIRED)' \
    'add_executable(mz mztest.c)' 'target_link_libraries(mz MINIZIP::minizip)' \
    'find_package(LibLZMA REQUIRED)' 'add_executable(lz lzmatest.c)' \
    'target_link_libraries(lz LibLZMA::LibLZMA)' \
    'find_package(lz4 REQUIRED)' 'add_executable(l4 lz4test.c)' \
    'target_link_libraries(l4 lz4::lz4)' \
    'find_package(lzo2 REQUIRED)' 'add_executable(lo lzotest.c)' \
    'target_link_libraries(lo lzo2::lzo2)' 'find_package(brotli REQUIRED)' 'add_executable(br brtest.c)' \
    'target_link_libraries(br brotli::brotlienc brotli::brotlidec)' \
    'find_package(LibArchive CONFIG REQUIRED)' 'add_executable(ar arctest.c)' \
    'target_link_libraries(ar LibArchive::LibArchive)' 'install(FILES arctest.c DESTINATION src)' \
    'find_package(PCRE2 CONFIG REQUIRED)' 'add_executable(pc pcretest.c)' \
    'target_link_libraries(pc PCRE2::8BIT PCRE2::32BIT)' \
    'find_package(expat CONFIG REQUIRED)' 'add_executable(ex exptest.c)' 'target_link_libraries(ex expat::expat)' \
    'find_package(cJSON CONFIG REQUIRED)' 'add_executable(cj cjsontest.c)' \
    'target_link_libraries(cj cjson_utils cjson)' \
    'find_package(inih CONFIG REQUIRED)' 'add_executable(ini initest.c)' 'target_link_libraries(ini inih::inih)' \
    'add_executable(inir inirtest.cpp)' 'target_link_libraries(inir inih::INIReader)' \
    'find_package(Curses REQUIRED)' 'add_executable(cu cursestest.c)' \
    'target_include_directories(cu PRIVATE ${CURSES_INCLUDE_DIRS})' 'target_link_libraries(cu ${CURSES_LIBRARIES})' \
    'find_package(PNG REQUIRED)' 'add_executable(pg pngcheck.c)' 'target_link_libraries(pg PNG::PNG)' \
    'find_package(JPEG REQUIRED)' 'find_package(libjpeg-turbo CONFIG REQUIRED)' 'add_executable(jp jpegcheck.c)' \
    'target_link_libraries(jp JPEG::JPEG libjpeg-turbo::turbojpeg-static)' \
    'find_package(libxml2 CONFIG REQUIRED)' 'add_executable(xm xml2test.c)' \
    'target_link_libraries(xm LibXml2::LibXml2)' \
    'find_package(SQLite3 CONFIG REQUIRED)' 'add_executable(sq sqlitetest.c)' \
    'target_link_libraries(sq SQLite::SQLite3)' \
    'set(CPACK_GENERATOR "ZIP;TGZ;TXZ;TZST;7Z")' 'include(CPack)' >"$state/$name-cmake.txt"
# What SQLite's shell does with files: writefile(), readfile(), fsdir() with its modes and times, the timer and .cd.
printf '%s\r\n' "CREATE TABLE t(a, b);" "INSERT INTO t VALUES(1, 'one'), (2, 'two');" \
    "SELECT 'shell', sum(a), group_concat(b) FROM t;" \
    "SELECT 'wrote', writefile('C:\\BZ\\OUT\\SUB\\F.TXT', 'DOS64');" \
    "SELECT 'read', CAST(readfile('C:\\BZ\\OUT\\SUB\\F.TXT') AS TEXT);" \
    "SELECT 'found', count(*) FROM fsdir('C:\\BZ\\OUT');" \
    "SELECT 'mode', lsmode(mode) FROM fsdir('C:\\BZ\\OUT\\SUB\\F.TXT');" \
    "SELECT 'stamped', writefile('C:\\BZ\\OUT\\T.TXT', 'x', 33188, 1000000000);" \
    "SELECT 'stamp', mtime FROM fsdir('C:\\BZ\\OUT\\T.TXT');" \
    '.timer on' "SELECT 'timed';" '.timer off' '.cd C:\\BZ\\OUT\\SUB' \
    "SELECT 'here', length(readfile('F.TXT'));" >"$state/$name-shell.sql"

# cJSON's own tests, each a program of its own, run where their documents are.
cjson_suite=(parse_examples parse_number parse_hex4 parse_string parse_array parse_object parse_value print_string
    print_number print_array print_object print_value misc_tests parse_with_opts compare_tests cjson_add readme_examples
    minify_tests json_patch_tests old_utils_tests misc_utils_tests)
cjson_run=()

for test in "${cjson_suite[@]}"; do
    cjson_run+=("C:\\TESTS\\CJSON\\$test >& AUX && ECHO cjson $test passed > AUX")
done

# libpng's own tests, run where their images are.
png_run=('CD C:\PNG' 'C:\TESTS\PNG\pngtest --strict pngtest.png >& AUX && ECHO png pngtest passed > AUX'
    'C:\TESTS\PNG\pnggetset >& NUL && ECHO png pnggetset passed > AUX')

for handling in discard save; do
    png_run+=("C:\\TESTS\\PNG\\pngunknown --strict default=$handling pngtest.png >& AUX && ECHO png $handling passed > AUX")
done

png_valid=(standard:--standard 'progressive:--standard --progressive-read --interlace' size:--size
    transform:--transform threshold:--gamma-threshold)

for test in "${png_valid[@]}"; do
    png_run+=("C:\\TESTS\\PNG\\pngvalid ${test#*:} >& AUX && ECHO png ${test%%:*} passed > AUX")
done

png_run+=('CD testpngs' 'FOR %%F IN (*.png) DO C:\TESTS\PNG\pngstest --log %%F >& ..\OUT.TXT || ECHO png failed %%F > AUX'
    'CD ..\pngsuite'
    'FOR %%F IN (*.png) DO C:\TESTS\PNG\pngimage --list-combos --log %%F >& ..\OUT.TXT || ECHO png failed %%F > AUX'
    'ECHO png images read > AUX')

# inih's own tests: each program, and the baseline that has what it writes.
inih_tests=(multi multi_max_line single disallow_inline_comments stop_on_first_error handler_lineno string heap
    heap_max_line heap_realloc heap_realloc_max_line heap_string call_handler_on_new_section allow_no_value alloc
    file_error)
inih_examples=(INIReaderExample:cpptest INIReaderExampleErrors:cpptesterrors)
inih_run=('CD C:\INIH\tests')

for test in "${inih_tests[@]}"; do
    inih_run+=("C:\\TESTS\\INIH\\unittest_$test > OUT.TXT"
        "FC /B OUT.TXT baseline_$test.txt > NUL && ECHO inih $test passed > AUX")
done

inih_run+=('CD C:\INIH\examples')

for test in "${inih_examples[@]}"; do
    inih_run+=("C:\\TESTS\\INIH\\${test%:*} > OUT.TXT"
        "FC /B OUT.TXT ${test#*:}.txt > NUL && ECHO inih ${test%:*} passed > AUX")
done

printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'CALL C:\DEV\DEVVARS' 'MD C:\BZ' 'CD C:\BZ' \
    'ECHO LIB-HOST > AUX' 'C:\TESTS\ZTEST > AUX' 'C:\TESTS\BZ2TEST > AUX' 'C:\TESTS\ZNGTEST > AUX' \
    'C:\TESTS\MZTEST KEEP > AUX' 'C:\TESTS\LZMATEST KEEP > AUX' 'C:\TESTS\LZ4TEST KEEP > AUX' \
    'C:\TESTS\LZOTEST > AUX' 'C:\TESTS\BRTEST KEEP > AUX' 'C:\TESTS\ARCTEST > AUX' \
    'C:\TESTS\PCRETEST > AUX' 'C:\TESTS\PCREJIT > AUX' \
    'SET EXPAT_ENTROPY_DEBUG=1' 'C:\TESTS\EXPTEST >& AUX' 'SET EXPAT_ENTROPY_DEBUG=' 'C:\TESTS\EXPSUITE >& AUX' \
    'C:\TESTS\CJSONTEST >& AUX' 'CD C:\CJSON' "${cjson_run[@]}" 'CD C:\BZ' \
    'C:\TESTS\INITEST >& AUX' 'C:\TESTS\INIRTEST >& AUX' "${inih_run[@]}" 'CD C:\BZ' \
    'C:\TESTS\CURSESTEST >& AUX' \
    'C:\TESTS\PNGCHECK >& AUX' "${png_run[@]}" 'CD C:\BZ' \
    'C:\TESTS\JPEGCHEK >& AUX' 'CD C:\JPEG' 'CALL JT.BAT' 'ECHO jpeg tests run > AUX' 'CD C:\BZ' \
    'C:\TESTS\SQLITETEST >& AUX' \
    'C:\TESTS\SPEEDTST --verify --size 5 SPEED.DB >& AUX && ECHO speedtest1 passed > AUX' \
    'C:\APPS\BIN\SQLITE3 SHELL.DB < SH.SQL >& AUX' 'CD C:\BZ' \
    'C:\APPS\BIN\SQLITE3 SHELL.DB "SELECT count(*) + 40 AS answer FROM t" >& AUX' \
    'C:\TESTS\XML2TEST >& AUX' 'CD C:\XML2' 'C:\TESTS\XML2RUN >& AUX' \
    'C:\TESTS\XML2PARS >& AUX && ECHO xml2pars passed > AUX' 'C:\TESTS\XML2CAT >& AUX && ECHO xml2cat passed > AUX' \
    'C:\TESTS\XML2API >& AUX && ECHO xml2api passed > AUX' 'C:\TESTS\XML2CHAR >& AUX && ECHO xml2char passed > AUX' \
    'C:\TESTS\XML2DICT >& AUX && ECHO xml2dict passed > AUX' 'CD C:\BZ' \
    'ECHO LIB-LIST > AUX' 'PKG LIST > AUX' \
    'PKG OWNER C:\DEV\INCLUDE\BZLIB.H C:\DEV\LIB\LIBBZ2.A C:\DEV\LIB\LIBZ.A > AUX' \
    'PKG VERIFY SDK LIBBZ2 ZLIB-NG LIBLZMA LIBLZ4 LIBLZO BROTLI LIBARCHIVE PCRE2 > AUX' \
    'PKG VERIFY EXPAT CJSON INIH LIBXML2 MINIZIP > AUX' \
    'PKG VERIFY LIBSQLITE SQLITE PDCURSES LIBPNG LIBJPEG > AUX' \
    'ECHO LIB-CLANG > AUX' 'CLANG -o BZ.EXE BZ2TEST.C -lbz2 >& AUX' 'BZ > AUX' 'DEL BZ.EXE' \
    'CLANG -o ZNG.EXE ZNGTEST.C -lz-ng -lz >& AUX' 'ZNG > AUX' 'MD MZ' \
    'CLANG -o MZ.EXE MZTEST.C -IC:\DEV\INCLUDE\MINIZIP -lminizip -lbz2 -llzma -lzstd -lmbedcrypto -lz >& AUX' \
    'CD MZ' '..\MZ > AUX' 'CD ..' 'CLANG -o LZ.EXE LZMATEST.C -llzma >& AUX' 'LZ > AUX' \
    'CLANG -o L4.EXE LZ4TEST.C -llz4 >& AUX' 'L4 KEEP > AUX' \
    'CLANG -o LO.EXE LZOTEST.C -llzo2 >& AUX' 'LO > AUX' \
    'CLANG -o BR.EXE BRTEST.C -lbrotlienc -lbrotlidec -lbrotlicommon >& AUX' 'BR KEEP > AUX' \
    'CLANG -o AR.EXE ARCTEST.C -larchive -lz -lbz2 -llzma -llz4 -lzstd -lmbedcrypto -lexpat >& AUX' 'AR > AUX' \
    'CLANG -o PC.EXE PCRETEST.C -lpcre2-8 -lpcre2-32 >& AUX' 'PC > AUX' \
    'CLANG -o EX.EXE EXPTEST.C -lexpat >& AUX' 'EX > AUX' \
    'CLANG -o CJ.EXE CJSONTEST.C -IC:\DEV\INCLUDE\CJSON -lcjson_utils -lcjson -lm >& AUX' 'CJ > AUX' \
    'CLANG -o INI.EXE INITEST.C -linih >& AUX' 'INI > AUX' \
    'CALL CLANG++ -o INIR.EXE INIRTEST.CPP -lINIReader -linih >& AUX' 'INIR > AUX' \
    'CLANG -o CU.EXE CURSESTEST.C -lpdcurses >& AUX' 'CU > AUX' \
    'CLANG -o PG.EXE PNGCHECK.C -lpng -lz -lm >& AUX' 'PG > AUX' \
    'CLANG -o JP.EXE JPEGCHECK.C -lturbojpeg -ljpeg -lz >& AUX' 'JP > AUX' \
    'CLANG -o SQ.EXE SQLITETEST.C -lsqlite3 -lm >& AUX' 'SQ >& AUX' \
    'CLANG -o XM.EXE XML2TEST.C -IC:\DEV\INCLUDE\LIBXML2 -lxml2 >& AUX' 'XM > AUX' \
    'ECHO LIB-CMAKE > AUX' 'CMAKE -G Ninja -B B >& AUX' 'NINJA -C B >& AUX' 'B\BZ > AUX' 'B\ZNG > AUX' \
    'CD MZ' '..\B\MZ > AUX' 'CD ..' 'B\LZ > AUX' \
    'B\L4 KEEP > AUX' 'B\LO > AUX' 'B\BR KEEP > AUX' \
    'B\AR KEEP > AUX' 'B\PC > AUX' 'B\EX > AUX' 'B\CJ > AUX' 'B\INI > AUX' 'B\INIR > AUX' 'B\CU > AUX' 'B\PG > AUX' 'B\JP > AUX' \
    'B\SQ >& AUX' 'B\XM > AUX' \
    'ECHO LIB-TAR > AUX' 'CMAKE -E tar tf ARCTEST.DIR\SRC.TZS >& AUX' 'CD ARCTEST.DIR' \
    'CMAKE -E tar cf ..\CM.ZIP --format=zip SRC >& AUX' 'CMAKE -E tar cf ..\CM.7Z --format=7zip SRC >& AUX' \
    'CMAKE -E tar cJf ..\CM.TXZ SRC >& AUX' 'CD ..' 'MD CM' 'CD CM' 'CMAKE -E tar xf ..\CM.TXZ >& AUX' \
    'CMAKE -E compare_files SRC\DATA.BIN ..\ARCTEST.DIR\SRC\DATA.BIN && ECHO CMake extracts the same > AUX' \
    'CMAKE -E tar xf ..\CM.7Z >& AUX' \
    'CMAKE -E compare_files SRC\DATA.BIN ..\ARCTEST.DIR\SRC\DATA.BIN && ECHO and from 7z > AUX' \
    'CD ..\B' 'CPACK >& AUX' 'DIR /B bz-* > AUX' 'CD ..' \
    'ECHO LIB-DEBUG > AUX' 'PKG REPO ADD /DEBUG LIBS C:\DBGPKG >& AUX' 'PKG INSTALL /DEBUG LIBBZ2 /Y >& AUX' \
    'CLANG -g -o BZG.EXE BZ2TEST.C -LC:\DEV\LIB\DEBUG -lbz2 >& AUX' 'DEBUG BZG.EXE < BZG.DBS > AUX' 'ECHO. > AUX' \
    'ECHO LIB-NEEDED > AUX' 'PKG REMOVE SDK /Y >& AUX' \
    'PKG REMOVE LIBBZ2 /Y >& AUX' 'IF EXIST C:\DEV\LIB\LIBBZ2.A ECHO minizip-ng keeps it > AUX' \
    'ECHO LIB-REMOVE > AUX' 'PKG REMOVE MINIZIP LIBARCHIVE LIBBZ2 /Y >& AUX' \
    'IF NOT EXIST C:\DEV\INCLUDE\BZLIB.H IF NOT EXIST C:\DEV\LIB\LIBBZ2.A ECHO its files are gone > AUX' \
    'IF NOT EXIST C:\DEV\LIB\DEBUG\LIBBZ2.A ECHO its debug package is gone > AUX' \
    'PKG VERIFY SDK > AUX' 'CLANG -o HELLO.EXE C:\DEV\SAMPLES\HELLO\HELLO.C >& AUX' 'HELLO > AUX' \
    'CLANG -o BZ.EXE BZ2TEST.C -lbz2 >& AUX' 'IF NOT EXIST BZ.EXE ECHO no library, no program > AUX' \
    'ECHO LIB-INSTALL > AUX' 'PKG INSTALL LIBBZ2 /Y >& AUX' \
    'CLANG -o BZ.EXE BZ2TEST.C -lbz2 >& AUX' 'BZ > AUX' \
    'ECHO LIB-SETUP-WITH > AUX' 'SETUP /DISK:2 /NOBOOT /Y >& AUX' \
    'ECHO LIB-SETUP-WITHOUT > AUX' 'SETUP /DISK:3 /NOBOOT /WITHOUT:SDK /Y >& AUX' \
    'ECHO LIB-END > AUX' 'REBOOT /P' >"$state/$name-autoexec.bat"
printf '%s\r\n' '.BP BZ2_bzopen' 'G' '.K' 'Q' >"$state/$name-debug.txt"
mmd -i "$boot@@1M" ::/BZ 2>/dev/null
mcopy -o -i "$boot@@1M" "$state/$name-autoexec.bat" ::/AUTOEXEC.BAT
# A zone with summer time, which the dates of archives must not depend on.
printf 'TZ=Europe/Madrid\r\n' >"$state/$name-config.sys"
mcopy -o -i "$boot@@1M" "$state/$name-config.sys" ::/CONFIG.SYS
mcopy -o -i "$boot@@1M" "$state/$name-cmake.txt" ::/BZ/CMakeLists.txt
mcopy -o -i "$boot@@1M" "$root/tests/sdk/bz2test/bz2test.c" ::/BZ/bz2test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/zngtest/zngtest.c" ::/BZ/zngtest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/mztest/mztest.c" ::/BZ/mztest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/lzmatest/lzmatest.c" ::/BZ/lzmatest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/lz4test/lz4test.c" ::/BZ/lz4test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/lzotest/lzotest.c" ::/BZ/lzotest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/brtest/brtest.c" ::/BZ/brtest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/arctest/arctest.c" ::/BZ/arctest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/pcretest/pcretest.c" ::/BZ/pcretest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/exptest/exptest.c" ::/BZ/exptest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/cjsontest/cjsontest.c" ::/BZ/cjsontest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/initest/initest.c" ::/BZ/initest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/initest/inirtest.cpp" ::/BZ/inirtest.cpp
mcopy -o -i "$boot@@1M" "$root/tests/sdk/cursestest/cursestest.c" ::/BZ/cursestest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/pngcheck/pngcheck.c" ::/BZ/pngcheck.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/jpegcheck/jpegcheck.c" ::/BZ/jpegcheck.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/xml2test/xml2test.c" ::/BZ/xml2test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sqlitetest/sqlitetest.c" ::/BZ/sqlitetest.c
mcopy -o -i "$boot@@1M" "$state/$name-shell.sql" ::/BZ/SH.SQL
mcopy -o -i "$boot@@1M" "$state/$name-debug.txt" ::/BZ/BZG.DBS
rm -f "$log"

# shellcheck disable=SC2086
timeout "${TIMEOUT:-7200}" "$qemu" -name "dos64-$name" -machine q35 $accel -m 2048 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -device ahci,id=ahci \
    -drive "if=none,id=boot,format=raw,file=$boot" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
    -drive "if=none,id=with,format=raw,file=$state/$name-with.img" -device ide-hd,drive=with,bus=ahci.1 \
    -drive "if=none,id=without,format=raw,file=$state/$name-without.img" -device ide-hd,drive=without,bus=ahci.2

failures=0

# The log between two marks.
part() { tr -d '\r' <"$log" | sed -n "/^$1/,/^$2/p"; }

check() # <what> <first mark> <last mark> <pattern>
{
    # Not grep -q, which ends at the first match: what writes to it then fails, and with pipefail so does the check.
    if part "$2" "$3" | grep -E "$4" >/dev/null; then
        echo "ok   $1"
    else
        echo "FAIL $1"
        failures=$((failures + 1))
    fi
}

check "the SDK's own zlib and Zstandard" LIB-HOST LIB-LIST '^ztest: ok'
check "a program built on the host" LIB-HOST LIB-LIST '^bz2test: ok'
check "and zlib-ng's" LIB-HOST LIB-LIST '^zngtest: ok'
check "and liblzma's" LIB-HOST LIB-LIST '^lzmatest: ok'
check "and liblz4's" LIB-HOST LIB-LIST '^lz4test: ok'
check "and liblzo2's" LIB-HOST LIB-LIST '^lzotest: ok'
check "and Brotli's" LIB-HOST LIB-LIST '^brtest: ok'
check "and libarchive's" LIB-HOST LIB-LIST '^arctest: ok'
check "and PCRE2's" LIB-HOST LIB-LIST '^pcretest: ok'
check "PCRE2's own of its compiler" LIB-HOST LIB-LIST '^All JIT regression tests are successfully passed'
check "with wrong UTF-8" LIB-HOST LIB-LIST '^All invalid UTF8 JIT regression tests are successfully passed'
check "and wrong UTF-32" LIB-HOST LIB-LIST '^All invalid UTF32 JIT regression tests are successfully passed'
check "and Expat's" LIB-HOST LIB-LIST '^exptest: ok'
check "whose salt is DOS64's random numbers" LIB-HOST LIB-LIST '^expat: Entropy: RANDOM\$'
check "Expat's own tests" LIB-HOST LIB-LIST '^100%: Checks: [0-9]+, Failed: 0'
check "and cJSON's" LIB-HOST LIB-LIST '^cjsontest: ok'

for test in "${cjson_suite[@]}"; do
    check "cJSON's own $test" LIB-HOST LIB-LIST "^cjson $test passed"
done

check "and inih's" LIB-HOST LIB-LIST '^initest: ok'
check "and INIReader's" LIB-HOST LIB-LIST '^inirtest: ok'

for test in "${inih_tests[@]}" "${inih_examples[@]%:*}"; do
    check "inih's own $test" LIB-HOST LIB-LIST "^inih $test passed"
done

check "and PDCurses'" LIB-HOST LIB-LIST '^cursestest: ok'
check "and libpng's" LIB-HOST LIB-LIST '^pngcheck: ok'

for test in pngtest pnggetset discard save "${png_valid[@]%%:*}"; do
    check "libpng's own $test" LIB-HOST LIB-LIST "^png $test passed"
done

check "its pngstest and pngimage read every image" LIB-HOST LIB-LIST '^png images read'
expect_no_png_failure() { ! part LIB-HOST LIB-LIST | grep '^png failed' >/dev/null; }

if expect_no_png_failure; then
    echo "ok   with none refused"
else
    echo "FAIL with none refused"
    failures=$((failures + 1))
fi

check "and libjpeg-turbo's" LIB-HOST LIB-LIST '^jpegcheck: ok'
check "libjpeg-turbo's own tests of its tools run" LIB-HOST LIB-LIST '^jpeg tests run'
rm -rf "$state/$name-jpeg"
mkdir "$state/$name-jpeg"
mcopy -n -Q -i "$boot@@1M" '::/JPEG/R/*' "$state/$name-jpeg" 2>/dev/null
wrong=0

while read -r sum number what || [ -n "$sum" ]; do
    if [ "$(md5sum "$state/$name-jpeg/$number" 2>/dev/null | cut -d' ' -f1)" != "$sum" ]; then
        echo "     wrong output: $what"
        wrong=$((wrong + 1))
    fi
done <"$state/$name-jpeg.sums"

if [ "$wrong" -eq 0 ] && [ -s "$state/$name-jpeg.sums" ]; then
    echo "ok   and write what they write everywhere"
else
    echo "FAIL and write what they write everywhere"
    failures=$((failures + 1))
fi

rm -rf "$state/$name-jpeg"
check "and SQLite's" LIB-HOST LIB-LIST '^sqlitetest: ok'
check "SQLite's speedtest1, verifying" LIB-HOST LIB-LIST '^speedtest1 passed'
check "its shell asks a database" LIB-HOST LIB-LIST '^shell\|3\|one,two'
check "writes a file, and its directories" LIB-HOST LIB-LIST '^wrote\|5'
check "reads it back" LIB-HOST LIB-LIST '^read\|DOS64'
check "lists a directory tree" LIB-HOST LIB-LIST '^found\|3'
check "with modes" LIB-HOST LIB-LIST '^mode\|-rw-rw-rw-'
check "gives a file a time, and reads it" LIB-HOST LIB-LIST '^stamp\|1000000000'
check "times a query" LIB-HOST LIB-LIST '^Run Time: real [0-9.]+'
check "and changes directory" LIB-HOST LIB-LIST '^here\|5'
check "its command line takes SQL" LIB-HOST LIB-LIST '^42'
check "and libxml2's" LIB-HOST LIB-LIST '^xml2test: ok'
check "libxml2's own regression tests" LIB-HOST LIB-LIST '^Total [0-9]{4} tests, no errors'

for test in pars cat api char dict; do
    check "and its $test ones" LIB-HOST LIB-LIST "^xml2$test passed"
done

check "and minizip-ng's" LIB-HOST LIB-LIST '^mztest: ok'
check "zlib-ng's package is installed" LIB-LIST LIB-CLANG '^ *ZLIB-NG '
check "and liblzma's" LIB-LIST LIB-CLANG '^ *LIBLZMA '
check "and liblz4's" LIB-LIST LIB-CLANG '^ *LIBLZ4 '
check "and liblzo2's" LIB-LIST LIB-CLANG '^ *LIBLZO '
check "and Brotli's" LIB-LIST LIB-CLANG '^ *BROTLI '
check "and libarchive's" LIB-LIST LIB-CLANG '^ *LIBARCHIVE '
check "and PCRE2's" LIB-LIST LIB-CLANG '^ *PCRE2 '
check "and Expat's" LIB-LIST LIB-CLANG '^ *EXPAT '
check "and cJSON's" LIB-LIST LIB-CLANG '^ *CJSON '
check "and inih's" LIB-LIST LIB-CLANG '^ *INIH '
check "and libxml2's" LIB-LIST LIB-CLANG '^ *LIBXML2 '
check "and PDCurses'" LIB-LIST LIB-CLANG '^ *PDCURSES '
check "and libpng's" LIB-LIST LIB-CLANG '^ *LIBPNG '
check "and libjpeg-turbo's" LIB-LIST LIB-CLANG '^ *LIBJPEG '
check "and SQLite's" LIB-LIST LIB-CLANG '^ *LIBSQLITE '
check "and SQLite's shell" LIB-LIST LIB-CLANG '^ *SQLITE '
check "and minizip-ng's" LIB-LIST LIB-CLANG '^ *MINIZIP '
check "the package is installed" LIB-LIST LIB-CLANG '^ *LIBBZ2 '
check "the header is the library's" LIB-LIST LIB-CLANG 'BZLIB\.H.*LIBBZ2|LIBBZ2.*BZLIB\.H'
check "zlib is the SDK's" LIB-LIST LIB-CLANG 'LIBZ\.A.*SDK|SDK.*LIBZ\.A'
check "clang links it" LIB-CLANG LIB-CMAKE '^bz2test: ok'
check "and zlib-ng" LIB-CLANG LIB-CMAKE '^zngtest: ok'
check "and liblzma" LIB-CLANG LIB-CMAKE '^lzmatest: ok'
check "and liblz4" LIB-CLANG LIB-CMAKE '^lz4test: ok'
check "and liblzo2" LIB-CLANG LIB-CMAKE '^lzotest: ok'
check "and Brotli" LIB-CLANG LIB-CMAKE '^brtest: ok'
check "and libarchive" LIB-CLANG LIB-CMAKE '^arctest: ok'
check "and PCRE2" LIB-CLANG LIB-CMAKE '^pcretest: ok'
check "and Expat" LIB-CLANG LIB-CMAKE '^exptest: ok'
check "and cJSON" LIB-CLANG LIB-CMAKE '^cjsontest: ok'
check "and inih" LIB-CLANG LIB-CMAKE '^initest: ok'
check "and INIReader" LIB-CLANG LIB-CMAKE '^inirtest: ok'
check "and libxml2" LIB-CLANG LIB-CMAKE '^xml2test: ok'
check "and PDCurses" LIB-CLANG LIB-CMAKE '^cursestest: ok'
check "and libpng" LIB-CLANG LIB-CMAKE '^pngcheck: ok'
check "and libjpeg-turbo" LIB-CLANG LIB-CMAKE '^jpegcheck: ok'
check "and SQLite" LIB-CLANG LIB-CMAKE '^sqlitetest: ok'
check "and minizip-ng" LIB-CLANG LIB-CMAKE '^mztest: ok'
check "CMake finds it" LIB-CMAKE LIB-TAR '^bz2test: ok'
check "and zlib-ng" LIB-CMAKE LIB-TAR '^zngtest: ok'
check "and liblzma" LIB-CMAKE LIB-TAR '^lzmatest: ok'
check "and liblz4" LIB-CMAKE LIB-TAR '^lz4test: ok'
check "and liblzo2" LIB-CMAKE LIB-TAR '^lzotest: ok'
check "and Brotli" LIB-CMAKE LIB-TAR '^brtest: ok'
check "and libarchive" LIB-CMAKE LIB-TAR '^arctest: ok'
check "and PCRE2" LIB-CMAKE LIB-TAR '^pcretest: ok'
check "and Expat" LIB-CMAKE LIB-TAR '^exptest: ok'
check "and cJSON" LIB-CMAKE LIB-TAR '^cjsontest: ok'
check "and inih" LIB-CMAKE LIB-TAR '^initest: ok'
check "and INIReader" LIB-CMAKE LIB-TAR '^inirtest: ok'
check "and libxml2" LIB-CMAKE LIB-TAR '^xml2test: ok'
check "and PDCurses, as FindCurses finds it" LIB-CMAKE LIB-TAR '^cursestest: ok'
check "and libpng, as FindPNG finds it" LIB-CMAKE LIB-TAR '^pngcheck: ok'
check "and libjpeg-turbo" LIB-CMAKE LIB-TAR '^jpegcheck: ok'
check "and SQLite" LIB-CMAKE LIB-TAR '^sqlitetest: ok'
check "and minizip-ng, with the libraries it needs" LIB-CMAKE LIB-TAR '^mztest: ok'
check "CMake lists libarchive's archive" LIB-TAR LIB-DEBUG '^SRC/READONLY\.TXT'
check "and extracts its own" LIB-TAR LIB-DEBUG '^CMake extracts the same'
check "and a 7z one" LIB-TAR LIB-DEBUG '^and from 7z'
check "CPack makes its packages" LIB-TAR LIB-DEBUG '^bz-0\.1\.1-DOS64\.tar\.zst'
check "DEBUG stops in the library, at its source's line" LIB-DEBUG LIB-NEEDED 'BZ2_bzopen.*bzlib\.c:[0-9]+'
check "the SDK stays while it is there" LIB-NEEDED LIB-REMOVE 'LIBBZ2'
check "and it while minizip-ng is" LIB-NEEDED LIB-REMOVE '^minizip-ng keeps it'
check "removed, its files are gone" LIB-REMOVE LIB-INSTALL '^its files are gone'
check "and its debug package's" LIB-REMOVE LIB-INSTALL '^its debug package is gone'
check "the SDK works without it" LIB-REMOVE LIB-INSTALL '^Hello from DOS64!'
check "nothing links it then" LIB-REMOVE LIB-INSTALL '^no library, no program'
check "installed again, clang links it" LIB-INSTALL LIB-SETUP-WITH '^bz2test: ok'

# What SETUP installed: the first partition of each disk is where its files are, or the one after the EFI System's.
has() # <disk> <file>
{
    local start

    for start in $(sfdisk -d "$state/$name-$1.img" 2>/dev/null | sed -n 's/.*start= *\([0-9]*\),.*/\1/p'); do
        mdir -b -i "$state/$name-$1.img@@$((start * 512))" "::/$2" >/dev/null 2>&1 && return 0
    done

    return 1
}

expect() # <what> <command...>
{
    local what="$1"

    shift

    if "$@"; then
        echo "ok   $what"
    else
        echo "FAIL $what"
        failures=$((failures + 1))
    fi
}

lacks() { ! has "$@"; }

# Whether the disk's AUTOEXEC.BAT adds \APPS\BIN to the PATH.
appsinpath() # <disk>
{
    local start

    for start in $(sfdisk -d "$state/$name-$1.img" 2>/dev/null | sed -n 's/.*start= *\([0-9]*\),.*/\1/p'); do
        mtype -i "$state/$name-$1.img@@$((start * 512))" ::/AUTOEXEC.BAT 2>/dev/null |
            grep -F 'C:\APPS\BIN' >/dev/null && return 0
    done

    return 1
}

expect "SETUP installs the SDK" has with DEV/BIN/CLANG.EXE
expect "and the library" has with DEV/LIB/libbz2.a
expect "and zlib-ng" has with DEV/LIB/libz-ng.a
expect "and liblzma" has with DEV/LIB/liblzma.a
expect "and liblz4" has with DEV/LIB/liblz4.a
expect "and liblzo2" has with DEV/LIB/liblzo2.a
expect "and Brotli" has with DEV/LIB/libbrotlienc.a
expect "and libarchive" has with DEV/LIB/libarchive.a
expect "and PCRE2" has with DEV/LIB/libpcre2-8.a
expect "and Expat" has with DEV/LIB/libexpat.a
expect "and cJSON" has with DEV/LIB/libcjson.a
expect "and inih" has with DEV/LIB/libinih.a
expect "and PDCurses" has with DEV/LIB/libpdcurses.a
expect "and libpng" has with DEV/LIB/libpng16.a
expect "and libjpeg-turbo" has with DEV/LIB/libturbojpeg.a
expect "and libxml2" has with DEV/LIB/libxml2.a
expect "and minizip-ng" has with DEV/LIB/libminizip.a
expect "and SQLite" has with DEV/LIB/libsqlite3.a
expect "and its shell" has with APPS/BIN/SQLITE3.EXE
expect "which is there without the SDK" has without APPS/BIN/SQLITE3.EXE
expect "with \APPS\BIN in the PATH" appsinpath without
expect "SETUP /WITHOUT:SDK installs DOS64" has without DOS64.SYS
expect "and not the SDK" lacks without DEV/BIN/CLANG.EXE
expect "nor the library" lacks without DEV/LIB/libbz2.a

# The archives that \TESTS\MZTEST left, read by the host's 7-Zip, which knows none of its mistakes. Its zstd is only in
# some builds of it, and is left out.
if command -v 7z >/dev/null; then
    rm -rf "$state/$name-zips"
    mkdir "$state/$name-zips"
    mcopy -s -n -Q -i "$boot@@1M" ::/BZ/MZTEST.DIR "$state/$name-zips" || true

    for zip in STORE DEFLATE BZIP2 LZMA XZ PKCRYPT AES OLD; do
        expect "7-Zip reads $zip.ZIP" 7z t -pdos "$state/$name-zips/MZTEST.DIR/$zip.ZIP" -bso0 -bse0
    done

    rm -rf "$state/$name-zips"
fi

# And the files LZMATEST left, read by the host's xz.
if command -v xz >/dev/null; then
    for file in LZMATEST.XZ LZMATEST.LZM; do
        mcopy -n -Q -i "$boot@@1M" "::/BZ/$file" "$state/$name-$file"
        expect "xz reads $file" xz -t --format=auto "$state/$name-$file"
        rm -f "$state/$name-$file"
    done
fi

if command -v lz4 >/dev/null; then
    mcopy -n -Q -i "$boot@@1M" ::/BZ/LZ4TEST.LZ4 "$state/$name.lz4"
    expect "lz4 reads LZ4TEST.LZ4" lz4 -t -q "$state/$name.lz4"
    rm -f "$state/$name.lz4"
fi

if command -v brotli >/dev/null; then
    mcopy -n -Q -i "$boot@@1M" ::/BZ/BRTEST.BR "$state/$name.br"
    expect "brotli reads BRTEST.BR" brotli -t "$state/$name.br"
    rm -f "$state/$name.br"
fi

# What libarchive wrote, the SDK's and CMake's, read by the host's 7-Zip and, for the formats it lacks, bsdtar. The text
# of an mtree specification names the files beside it.
if command -v 7z >/dev/null; then
    rm -rf "$state/$name-archives"
    mkdir "$state/$name-archives"
    mcopy -s -n -Q -i "$boot@@1M" ::/BZ/ARCTEST.DIR ::/BZ/CM.ZIP ::/BZ/CM.7Z ::/BZ/CM.TXZ \
        "$state/$name-archives" || true

    for file in ARCTEST.DIR/{SRC.TGZ,SRC.TBZ,SRC.TXZ,SRC.TZ,SRC.ZIP,AES.ZIP,OLD.ZIP,LZMA2.7Z,BZIP2.7Z,SRC.ISO} \
        CM.{ZIP,7Z,TXZ}; do
        expect "7-Zip reads $file" 7z t "-pDOS64 rules" "$state/$name-archives/$file" -bso0 -bse0
    done

    if command -v bsdtar >/dev/null; then
        for file in "$state/$name-archives"/ARCTEST.DIR/SRC.{TGZ,TBZ,TXZ,TL4,TZS,TLZ,TZ,CPZ,ZIP,ISO}; do
            rm -rf "$state/$name-out"
            mkdir "$state/$name-out"
            expect "bsdtar extracts ${file##*/}" bsdtar -xf "$file" -C "$state/$name-out"
            expect "the same files" diff -r "$state/$name-archives/ARCTEST.DIR/SRC" "$state/$name-out/SRC"
            chmod -R u+w "$state/$name-out"
        done

        rm -rf "$state/$name-out"
    fi

    # The first bsdtar that was built with an XML library, and xar, which cannot read all of its own compressions.
    for tar in bsdtar /usr/bin/bsdtar; do
        "$tar" --format xar -cf /dev/null -T /dev/null 2>/dev/null || continue

        for file in {SRC,BZIP2,XZ,LZMA,STORED}.XAR; do
            mkdir "$state/$name-out"
            expect "bsdtar extracts $file" "$tar" -xf "$state/$name-archives/ARCTEST.DIR/$file" -C "$state/$name-out"
            expect "the same files" diff -r "$state/$name-archives/ARCTEST.DIR/SRC" "$state/$name-out/SRC"
            chmod -R u+w "$state/$name-out"
            rm -rf "$state/$name-out"
        done

        break
    done

    if command -v xar >/dev/null; then
        for file in {SRC,BZIP2}.XAR; do
            mkdir "$state/$name-out"
            expect "xar extracts $file" env -C "$state/$name-out" xar -xf "$state/$name-archives/ARCTEST.DIR/$file"
            expect "the same files" diff -r "$state/$name-archives/ARCTEST.DIR/SRC" "$state/$name-out/SRC"
            chmod -R u+w "$state/$name-out"
            rm -rf "$state/$name-out"
        done
    fi

    chmod -R u+w "$state/$name-archives"
    rm -rf "$state/$name-archives"
fi

if [ "$failures" -ne 0 ]; then
    echo "FAIL: $failures checks; see $log"
    exit 1
fi

rm -f "$boot" "$vars" "$state/$name-with.img" "$state/$name-without.img" "$state/$name-autoexec.bat" \
    "$state/$name-cmake.txt" "$state/$name-debug.txt" "$state/$name-config.sys" \
    "$state/$name-shell.sql" "$state/$name-jpeg.bat" "$state/$name-jpeg.sums"
echo "PASS"