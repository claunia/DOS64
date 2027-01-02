#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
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
# LIBPNG, GIFLIB, LIBWEBP, LIBJPEG, LIBDAV1D, LIBAOM, LIBDE265, LIBKVAZAAR, LIBAVIF, LIBHEIF, LIBSQLITE, LIBXML2,
# LIBARCHIVE and MINIZIP, which need LIBBZ2, used by programs built the same ways. libpng's, libjpeg-turbo's, libxml2's,
# cJSON's and inih's own tests are run on their documents, SQLite's speedtest1 checks its results, and its shell, the
# SQLITE package's, is used on files.
# FluidSynth's programs play on the virtual machine's sound card, whose driver CONFIG.SYS then loads.
# CMake's own libarchive, which has DOS64's sources of the SDK's, makes and extracts archives too, with "cmake -E tar"
# and CPack.
#
# Usage: tests/lemu/sdk-libraries/run.sh [library...]
#
# With no library it checks all of them. Given some, by their package's name in any case, such as libjpeg or cjson
# (sqlite is libsqlite and its shell), it builds, runs and checks only theirs, and SETUP installing them. What is
# LIBBZ2's alone, its debug package, removing it and SETUP leaving out the SDK, runs when it is among them.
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
libraries=(libbz2 zlib-ng liblzma liblz4 liblzo brotli libarchive pcre2 expat cjson inih
    pdcurses libpng giflib libwebp libjpeg
    libdav1d libaom libde265 libkvazaar libavif libheif libsqlite libxml2 minizip
    freetype harfbuzz libogg libvorbis libflac libopus opusfile dr_libs libxmp speexdsp fluidsynth libmt32emu sdl2
    sdl3 sdl2_image sdl3_image
    sdl2_mixer sdl3_mixer sdl2_ttf sdl3_ttf
    sdl2_net sdl3_net physfs tinygl box2d
    libnghttp2 libcurl chipmunk2d libssh2
    googletest unity)
selected=()

for argument in "$@"; do
    lib="${argument,,}"
    [ "$lib" = sqlite ] && lib=libsqlite

    if [[ " ${libraries[*]} " != *" $lib "* ]]; then
        echo "Unknown library $argument; one of: ${libraries[*]}" >&2
        exit 2
    fi

    selected+=("$lib")
done

[ ${#selected[@]} -eq 0 ] && full=1 || full=0
[ "$full" -eq 1 ] && selected=("${libraries[@]}")

want() { [[ " ${selected[*]} " == *" $1 "* ]]; }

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
if want libxml2; then
    mmd -i "$boot@@1M" ::/XML2
    mcopy -s -o -Q -i "$boot@@1M" "$root/third_party/libxml2/test" "$root/third_party/libxml2/result" ::/XML2 || exit 1
fi

if want libpng; then
    mmd -i "$boot@@1M" ::/PNG
    mcopy -s -o -Q -i "$boot@@1M" "$root/third_party/libpng/contrib/pngsuite" \
        "$root/third_party/libpng/contrib/testpngs" \
        "$root/third_party/libpng/pngtest.png" ::/PNG || exit 1
fi

if want giflib; then
    rm -rf "$state/$name-gif"
    mkdir "$state/$name-gif"
    python3 -I "$root/tests/lemu/sdk-libraries/gif-tests.py" batch "$root/third_party/giflib" "$state/$name-gif" ||
        exit 1
    mmd -i "$boot@@1M" ::/GIF
    mcopy -o -Q -i "$boot@@1M" "$state/$name-gif"/* ::/GIF || exit 1
    rm -rf "$state/$name-gif"
fi

if want libwebp; then
    mmd -i "$boot@@1M" ::/WEBP
    mcopy -o -Q -i "$boot@@1M" "$root"/third_party/libwebp-test-data/*.webp ::/WEBP || exit 1
    python3 -I "$root/tests/lemu/sdk-libraries/webp-tests.py" batch "$root/third_party/libwebp-test-data" \
        "$state/$name-webp.bat" || exit 1
    mcopy -o -Q -i "$boot@@1M" "$state/$name-webp.bat" ::/WEBP/WT.BAT || exit 1
    rm -f "$state/$name-webp.bat"
fi

# AV1 streams of the host's ffmpeg, of 8 and 10 bits, and the MD5 sums of what its dav1d decodes them to.
if want libdav1d || want libaom; then
    mmd -i "$boot@@1M" ::/AV1
    av1_sums=()

    for bits in 8 10; do
        format=yuv420p
        [ "$bits" = 10 ] && format=yuv420p10le
        ffmpeg -v error -y -f lavfi -i testsrc2=size=352x288:rate=25 -frames:v 30 -pix_fmt "$format" \
            -c:v libaom-av1 -cpu-used 8 -f ivf "$state/$name-s$bits.ivf" || exit 1
        av1_sums+=("$(ffmpeg -v error -c:v libdav1d -i "$state/$name-s$bits.ivf" -pix_fmt "$format" -f md5 - |
            sed 's/^MD5=//')")
        mcopy -o -Q -i "$boot@@1M" "$state/$name-s$bits.ivf" "::/AV1/S$bits.IVF" || exit 1
        rm -f "$state/$name-s$bits.ivf"
    done
fi

# What AOMENC.EXE and KVAZAAR.EXE encode, and the MD5 sum of its samples.
if want libaom || want libkvazaar || want libavif; then
    mmd -D s -i "$boot@@1M" ::/AV1 2>/dev/null
    ffmpeg -v error -y -f lavfi -i testsrc2=size=176x144:rate=25 -frames:v 10 -pix_fmt yuv420p \
        "$state/$name-e.y4m" || exit 1
    ffmpeg -v error -y -i "$state/$name-e.y4m" -f rawvideo "$state/$name-e.yuv" || exit 1
    source_sum="$(md5sum "$state/$name-e.yuv" | cut -c1-32)"
    mcopy -o -Q -i "$boot@@1M" "$state/$name-e.y4m" ::/AV1/E.Y4M || exit 1
    mcopy -o -Q -i "$boot@@1M" "$state/$name-e.yuv" ::/AV1/E.YUV || exit 1
    rm -f "$state/$name-e.y4m" "$state/$name-e.yuv"
fi

# The PNG images that AVIFENC.EXE encodes, and the MD5 sum of the first one's samples.
if want libavif; then
    for image in 1 2; do
        filter=null
        [ "$image" = 2 ] && filter=eq=brightness=-0.2
        ffmpeg -v error -y -f lavfi -i testsrc2=size=176x144:rate=1 -frames:v 1 -vf "$filter" -pix_fmt rgb24 \
            "$state/$name-$image.png" || exit 1
        mcopy -o -Q -i "$boot@@1M" "$state/$name-$image.png" "::/AV1/I$image.PNG" || exit 1
    done

    rgb_sum="$(ffmpeg -v error -i "$state/$name-1.png" -pix_fmt rgb24 -f rawvideo - | md5sum | cut -c1-32)"
    rm -f "$state/$name-1.png" "$state/$name-2.png"
fi

# The samples and test data of libde265 and libheif.
if want libde265 || want libheif; then
    mmd -i "$boot@@1M" ::/HEIF
    mcopy -o -Q -i "$boot@@1M" "$root/third_party/libde265/testdata/girlshy.h265" \
        "$root/third_party/libheif/examples/example.heic" ::/HEIF || exit 1
    mcopy -s -o -Q -i "$boot@@1M" "$root"/third_party/libheif/tests/data/* ::/HEIF || exit 1
fi

if want libjpeg; then
    # libjpeg-turbo's tests of its tools, as the build of the tools lists them, and the MD5 sums of what they write.
    mmd -i "$boot@@1M" ::/JPEG ::/JPEG/IMAGES
    mcopy -o -Q -i "$boot@@1M" "$root"/third_party/libjpeg-turbo/testimages/* ::/JPEG/IMAGES || exit 1
    python3 -I "$root/tests/lemu/sdk-libraries/jpeg-tests.py" "$root/build/$preset/sdk/programs/jpegsuite" \
        "$state/$name-jpeg.bat" "$state/$name-jpeg.sums" || exit 1
    mcopy -o -Q -i "$boot@@1M" "$state/$name-jpeg.bat" ::/JPEG/JT.BAT || exit 1
fi

if want cjson; then
    mmd -i "$boot@@1M" ::/CJSON
    mcopy -s -o -Q -i "$boot@@1M" "$root/third_party/cjson/tests/inputs" \
        "$root/third_party/cjson/tests/json-patch-tests" \
        ::/CJSON || exit 1
fi

if want inih; then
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
fi

for disk in with without; do
    rm -f "$state/$name-$disk.img"
    truncate -s 2G "$state/$name-$disk.img"
done

cmake=('cmake_minimum_required(VERSION 3.25)' 'project(bz C CXX)')

want libbz2 && cmake+=('find_package(BZip2 REQUIRED)' 'add_executable(bz bz2test.c)'
    'target_link_libraries(bz BZip2::BZip2)')
want zlib-ng && cmake+=('find_package(zlib-ng REQUIRED)' 'find_package(ZLIB REQUIRED)' 'add_executable(zng zngtest.c)'
    'target_link_libraries(zng zlib-ng::zlib ZLIB::ZLIB)')
want freetype && cmake+=('find_package(freetype CONFIG REQUIRED)' 'find_package(brotli CONFIG REQUIRED)'
    'add_executable(ft fttest.c)' 'target_link_libraries(ft freetype brotli::brotlienc m)')
want harfbuzz && cmake+=('find_package(harfbuzz CONFIG REQUIRED)' 'add_executable(hbt hbtest.c)'
    'target_link_libraries(hbt harfbuzz::subset harfbuzz::raster harfbuzz::vector harfbuzz::harfbuzz)')
want libogg && cmake+=('find_package(Ogg CONFIG REQUIRED)' 'add_executable(og oggtest.c)'
    'target_link_libraries(og Ogg::ogg)')
want libvorbis && cmake+=('find_package(Vorbis CONFIG REQUIRED)' 'add_executable(vo vorbistest.c)'
    'target_link_libraries(vo Vorbis::vorbisenc Vorbis::vorbisfile m)')
want libflac && cmake+=('find_package(FLAC CONFIG REQUIRED)' 'add_executable(fl flactest.cpp)'
    'target_link_libraries(fl FLAC::FLAC++)')
want opusfile && cmake+=('find_package(OpusFile CONFIG REQUIRED)' 'add_executable(op optest.c)'
    'target_link_libraries(op OpusFile::opusfile)')
want dr_libs && cmake+=('find_package(dr_libs CONFIG REQUIRED)' 'add_executable(dr drtest.c)'
    'target_link_libraries(dr dr_libs::dr_libs)')
want libxmp && cmake+=('find_package(libxmp CONFIG REQUIRED)' 'add_executable(xm xmptest.c)'
    'target_link_libraries(xm libxmp::xmp_static)')
want speexdsp && cmake+=('find_package(SpeexDSP CONFIG REQUIRED)' 'add_executable(sx spxtest.c)'
    'target_link_libraries(sx SpeexDSP::speexdsp)')
want physfs && cmake+=('find_package(PhysFS CONFIG REQUIRED)' 'add_executable(pf physfstest.c)'
    'target_link_libraries(pf PhysFS::PhysFS-static)')
want tinygl && cmake+=('find_package(TinyGL CONFIG REQUIRED)' 'add_executable(tg tinygltest.c)'
    'target_link_libraries(tg TinyGL::TinyGL)')
want box2d && cmake+=('find_package(box2d CONFIG REQUIRED)' 'add_executable(b2 box2dtest.c)'
    'target_link_libraries(b2 box2d::box2d)')
want libnghttp2 && cmake+=('find_package(nghttp2 CONFIG REQUIRED)' 'add_executable(ng nghttp2test.c)'
    'target_link_libraries(ng nghttp2::nghttp2_static)')
want libcurl && cmake+=('find_package(CURL CONFIG REQUIRED)' 'add_executable(ct curltest.c)'
    'target_link_libraries(ct CURL::libcurl)')
want libssh2 && cmake+=('find_package(Libssh2 CONFIG REQUIRED)' 'add_executable(sh ssh2test.c)'
    'target_link_libraries(sh Libssh2::libssh2)')
want googletest && cmake+=('find_package(GTest CONFIG REQUIRED)' 'add_executable(gt gtesttest.cpp)'
    'target_link_libraries(gt GTest::gmock GTest::gtest)')
want unity && cmake+=('find_package(unity CONFIG REQUIRED)' 'add_executable(ut unitytest.c)'
    'target_link_libraries(ut unity::framework)' 'add_executable(uf unityfixture.c)'
    'target_link_libraries(uf unity::framework)')
want chipmunk2d && cmake+=('find_package(Chipmunk CONFIG REQUIRED)' 'add_executable(cm chipmunktest.c)'
    'target_link_libraries(cm Chipmunk::chipmunk)')
want fluidsynth && cmake+=('find_package(FluidSynth CONFIG REQUIRED)' 'add_executable(fs fluidsynthtest.c)'
    'target_link_libraries(fs FluidSynth::libfluidsynth)')
want libmt32emu && cmake+=('find_package(MT32Emu CONFIG REQUIRED)' 'add_executable(mt mt32test.c)'
    'target_link_libraries(mt MT32Emu::mt32emu)')
want sdl2 && cmake+=('find_package(SDL2 CONFIG REQUIRED)' 'add_executable(sd sdl2test.c)'
    'target_link_libraries(sd PRIVATE SDL2::SDL2)')
want sdl3 && cmake+=('find_package(SDL3 CONFIG REQUIRED)' 'add_executable(s3 sdl3test.c)'
    'target_link_libraries(s3 PRIVATE SDL3::SDL3)')
want sdl2_image && cmake+=('find_package(SDL2 CONFIG REQUIRED)' 'find_package(SDL2_image CONFIG REQUIRED)'
    'add_executable(si sdl2imagetest.c)' 'target_link_libraries(si PRIVATE SDL2_image::SDL2_image SDL2::SDL2)'
    'set_target_properties(si PROPERTIES LINKER_LANGUAGE CXX)')
want sdl3_image && cmake+=('find_package(SDL3 CONFIG REQUIRED)' 'find_package(SDL3_image CONFIG REQUIRED)'
    'add_executable(s3i sdl3imagetest.c)' 'target_link_libraries(s3i PRIVATE SDL3_image::SDL3_image SDL3::SDL3)'
    'set_target_properties(s3i PROPERTIES LINKER_LANGUAGE CXX)')
want sdl2_mixer && cmake+=('find_package(SDL2 CONFIG REQUIRED)' 'find_package(SDL2_mixer CONFIG REQUIRED)'
    'add_executable(sm sdl2mixertest.c)' 'target_link_libraries(sm PRIVATE SDL2_mixer::SDL2_mixer SDL2::SDL2)'
    'set_target_properties(sm PROPERTIES LINKER_LANGUAGE CXX)')
want sdl3_mixer && cmake+=('find_package(SDL3 CONFIG REQUIRED)' 'find_package(SDL3_mixer CONFIG REQUIRED)'
    'add_executable(s3m sdl3mixertest.c)' 'target_link_libraries(s3m PRIVATE SDL3_mixer::SDL3_mixer SDL3::SDL3)'
    'set_target_properties(s3m PROPERTIES LINKER_LANGUAGE CXX)')
want sdl2_net && cmake+=('find_package(SDL2 CONFIG REQUIRED)' 'find_package(SDL2_net CONFIG REQUIRED)'
    'add_executable(sn sdl2nettest.c)' 'target_link_libraries(sn PRIVATE SDL2_net::SDL2_net SDL2::SDL2)')
want sdl3_net && cmake+=('find_package(SDL3 CONFIG REQUIRED)' 'find_package(SDL3_net CONFIG REQUIRED)'
    'add_executable(s3n sdl3nettest.c)' 'target_link_libraries(s3n PRIVATE SDL3_net::SDL3_net SDL3::SDL3)')
want sdl2_ttf && cmake+=('find_package(SDL2 CONFIG REQUIRED)' 'find_package(SDL2_ttf CONFIG REQUIRED)'
    'add_executable(tf sdl2ttftest.c)' 'target_link_libraries(tf PRIVATE SDL2_ttf::SDL2_ttf SDL2::SDL2)'
    'set_target_properties(tf PROPERTIES LINKER_LANGUAGE CXX)')
want sdl3_ttf && cmake+=('find_package(SDL3 CONFIG REQUIRED)' 'find_package(SDL3_ttf CONFIG REQUIRED)'
    'add_executable(s3t sdl3ttftest.c)' 'target_link_libraries(s3t PRIVATE SDL3_ttf::SDL3_ttf SDL3::SDL3)'
    'set_target_properties(s3t PROPERTIES LINKER_LANGUAGE CXX)')
want minizip && cmake+=('find_package(minizip REQUIRED)' 'add_executable(mz mztest.c)'
    'target_link_libraries(mz MINIZIP::minizip)')
want liblzma && cmake+=('find_package(LibLZMA REQUIRED)' 'add_executable(lz lzmatest.c)'
    'target_link_libraries(lz LibLZMA::LibLZMA)')
want liblz4 && cmake+=('find_package(lz4 REQUIRED)' 'add_executable(l4 lz4test.c)'
    'target_link_libraries(l4 lz4::lz4)')
want liblzo && cmake+=('find_package(lzo2 REQUIRED)' 'add_executable(lo lzotest.c)'
    'target_link_libraries(lo lzo2::lzo2)')
want brotli && cmake+=('find_package(brotli REQUIRED)' 'add_executable(br brtest.c)'
    'target_link_libraries(br brotli::brotlienc brotli::brotlidec)')
want libarchive && cmake+=('find_package(LibArchive CONFIG REQUIRED)' 'add_executable(ar arctest.c)'
    'target_link_libraries(ar LibArchive::LibArchive)' 'install(FILES arctest.c DESTINATION src)')
want pcre2 && cmake+=('find_package(PCRE2 CONFIG REQUIRED)' 'add_executable(pc pcretest.c)'
    'target_link_libraries(pc PCRE2::8BIT PCRE2::32BIT)')
want expat && cmake+=('find_package(expat CONFIG REQUIRED)' 'add_executable(ex exptest.c)'
    'target_link_libraries(ex expat::expat)')
want cjson && cmake+=('find_package(cJSON CONFIG REQUIRED)' 'add_executable(cj cjsontest.c)'
    'target_link_libraries(cj cjson_utils cjson)')
want inih && cmake+=('find_package(inih CONFIG REQUIRED)' 'add_executable(ini initest.c)'
    'target_link_libraries(ini inih::inih)' 'add_executable(inir inirtest.cpp)'
    'target_link_libraries(inir inih::INIReader)')
want pdcurses && cmake+=('find_package(Curses REQUIRED)' 'add_executable(cu cursestest.c)'
    'target_include_directories(cu PRIVATE ${CURSES_INCLUDE_DIRS})' 'target_link_libraries(cu ${CURSES_LIBRARIES})')
want giflib && cmake+=('find_package(GIF REQUIRED)' 'add_executable(gf gifcheck.c)'
    'target_link_libraries(gf GIF::GIF)')
want libwebp && cmake+=('find_package(WebP CONFIG REQUIRED)' 'add_executable(wp webpcheck.c)'
    'target_link_libraries(wp WebP::libwebpmux WebP::webpdemux WebP::webp WebP::sharpyuv)')
want libdav1d && cmake+=('find_package(dav1d CONFIG REQUIRED)' 'add_executable(dv dav1dcheck.c)'
    'target_link_libraries(dv dav1d::dav1d)')
want libaom && cmake+=('find_package(AOM CONFIG REQUIRED)' 'add_executable(ao aomcheck.c)'
    'target_link_libraries(ao AOM::aom)')
want libde265 && cmake+=('find_package(libde265 CONFIG REQUIRED)' 'add_executable(de de265check.cpp)'
    'target_link_libraries(de de265)')
want libkvazaar && cmake+=('find_package(kvazaar CONFIG REQUIRED)' 'add_executable(kv kvzcheck.c)'
    'find_package(libde265 CONFIG REQUIRED)' 'target_link_libraries(kv kvazaar::kvazaar de265)'
    'set_target_properties(kv PROPERTIES LINKER_LANGUAGE CXX)')
want libavif && cmake+=('find_package(libavif CONFIG REQUIRED)' 'add_executable(av avifcheck.c)'
    'target_link_libraries(av avif)')
want libheif && cmake+=('find_package(libheif CONFIG REQUIRED)' 'add_executable(hf heifcheck.cpp)'
    'target_link_libraries(hf heif)')
want libpng && cmake+=('find_package(PNG REQUIRED)' 'add_executable(pg pngcheck.c)'
    'target_link_libraries(pg PNG::PNG)')
want libjpeg && cmake+=('find_package(JPEG REQUIRED)' 'find_package(libjpeg-turbo CONFIG REQUIRED)'
    'add_executable(jp jpegcheck.c)' 'target_link_libraries(jp JPEG::JPEG libjpeg-turbo::turbojpeg-static)')
want libxml2 && cmake+=('find_package(libxml2 CONFIG REQUIRED)' 'add_executable(xm xml2test.c)'
    'target_link_libraries(xm LibXml2::LibXml2)')
want libsqlite && cmake+=('find_package(SQLite3 CONFIG REQUIRED)' 'add_executable(sq sqlitetest.c)'
    'target_link_libraries(sq SQLite::SQLite3)')
want libarchive && cmake+=('set(CPACK_GENERATOR "ZIP;TGZ;TXZ;TZST;7Z")' 'include(CPack)')
printf '%s\r\n' "${cmake[@]}" >"$state/$name-cmake.txt"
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
    png_run+=("C:\\TESTS\\PNG\\pngunknown --strict default=$handling pngtest.png >& AUX"\
" && ECHO png $handling passed > AUX")
done

png_valid=(standard:--standard 'progressive:--standard --progressive-read --interlace' size:--size
    transform:--transform threshold:--gamma-threshold)

for test in "${png_valid[@]}"; do
    png_run+=("C:\\TESTS\\PNG\\pngvalid ${test#*:} >& AUX && ECHO png ${test%%:*} passed > AUX")
done

png_run+=('CD testpngs'
    'FOR %%F IN (*.png) DO C:\TESTS\PNG\pngstest --log %%F >& ..\OUT.TXT || ECHO png failed %%F > AUX'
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

# AUTOEXEC.BAT, by phases: what the host built, PKG VERIFY, clang's builds, CMake's and its runs.
host=()
clang=()
built=()
[ "$full" -eq 1 ] && host+=('C:\TESTS\ZTEST > AUX')
want libbz2 && host+=('C:\TESTS\BZ2TEST > AUX'
    # A file of one block, which BZIP2RECOVER, given its full path, saves beside it.
    'COPY BZ2TEST.C R.C > NUL' 'C:\DOS64\BZIP2 R.C' 'C:\DEV\BIN\BZIP2RECOVER C:\BZ\R.C.bz2 >& NUL'
    'C:\DOS64\BZIP2 -dc rec00001R.C.bz2 > R.OUT'
    'FC /B R.OUT BZ2TEST.C > NUL && ECHO bzip2recover saves the block > AUX') &&
    clang+=('CLANG -o BZ.EXE BZ2TEST.C -lbz2 >& AUX' 'BZ > AUX' 'DEL BZ.EXE') && built+=('B\BZ > AUX')
want zlib-ng && host+=('C:\TESTS\ZNGTEST > AUX'
    # Its programs' standard input and output, redirected, are binary.
    'C:\DEV\BIN\MINIGZIP -c < C:\TESTS\ZNGTEST.EXE > Z.GZ' 'C:\DEV\BIN\MINIGZIP -d < Z.GZ > Z.OUT'
    'FC /B Z.OUT C:\TESTS\ZNGTEST.EXE > NUL && ECHO minigzip reads and writes redirected data > AUX'
    'C:\DEV\BIN\MINIDEFLATE -c -w 31 -9 < C:\TESTS\ZNGTEST.EXE > D.GZ' 'C:\DEV\BIN\MINIDEFLATE -c -d -w 31 < D.GZ > D.OUT'
    'FC /B D.OUT C:\TESTS\ZNGTEST.EXE > NUL && ECHO and minideflate does so too > AUX') &&
    clang+=('CLANG -o ZNG.EXE ZNGTEST.C -lz-ng -lz >& AUX' 'ZNG > AUX') && built+=('B\ZNG > AUX')
# minizip-ng's program: a directory archived with deflate, listed and extracted, and a wildcard's files with AES.
want minizip && host+=('MD ZT ZT\SUB' 'COPY C:\COMMAND.COM ZT\A.BIN > NUL' 'COPY C:\COMMAND.COM ZT\SUB\B.BIN > NUL'
    'C:\DEV\BIN\MINIZIP -o -9 Z.ZIP ZT >& AUX' 'C:\DEV\BIN\MINIZIP -l Z.ZIP >& AUX'
    'C:\DEV\BIN\MINIZIP -x -o -d ZX Z.ZIP >& AUX'
    'FC /B ZX\SUB\B.BIN C:\COMMAND.COM > NUL && ECHO minizip extracts what it archived > AUX'
    'C:\DEV\BIN\MINIZIP -o -s -p secret W.ZIP ZT\*.BIN >& AUX'
    'C:\DEV\BIN\MINIZIP -x -o -p secret -d WX W.ZIP >& AUX'
    'FC /B WX\A.BIN C:\COMMAND.COM > NUL && ECHO and with AES > AUX')
want freetype && host+=('C:\TESTS\FTTEST > AUX') &&
    clang+=('CLANG -o FT.EXE FTTEST.C -IC:\DEV\INCLUDE\FREETYPE2 -lfreetype -lpng -lz -lbrotlienc -lbrotlidec -lbrotlicommon -lm >& AUX'
        'FT > AUX') && built+=('B\FT > AUX')
want harfbuzz && host+=('C:\TESTS\HBTEST > AUX') &&
    clang+=('CLANG -o HBT.EXE HBTEST.C -IC:\DEV\INCLUDE\HARFBUZZ -IC:\DEV\INCLUDE\FREETYPE2 -lharfbuzz-subset -lharfbuzz-raster -lharfbuzz-vector -lharfbuzz -lfreetype -lpng -lz -lbrotlidec -lbrotlicommon -lm >& AUX'
        'HBT > AUX') && built+=('B\HBT > AUX')
want libogg && host+=('C:\TESTS\OGGTEST > AUX') &&
    clang+=('CLANG -o OG.EXE OGGTEST.C -logg >& AUX' 'OG > AUX') && built+=('B\OG > AUX')
want libvorbis && host+=('C:\TESTS\VORBISTEST KEEP > AUX') &&
    clang+=('CLANG -o VO.EXE VORBISTEST.C -lvorbisenc -lvorbisfile -lvorbis -logg -lm >& AUX' 'VO KEEP > AUX') &&
    built+=('B\VO KEEP > AUX')
# The FLAC package's programs, which come with libFLAC's check: the host's files come back from them bit for bit, tags
# go in and out, wildcards name files and redirected data passes.
want libflac && host+=('C:\TESTS\FLACTEST KEEP > AUX'
    'C:\APPS\BIN\FLAC -s -d -o W.WAV FLAC.FLA' 'C:\APPS\BIN\FLAC -s -j 4 -V -o W2.FLA W.WAV'
    'C:\APPS\BIN\FLAC -s -t W?.FLA && ECHO flac tests what its wildcards name > AUX'
    'C:\APPS\BIN\FLAC -s -d -c - < W2.FLA > W2.WAV' 'FC /B W.WAV W2.WAV > NUL && ECHO flac brings the sound back > AUX'
    'C:\APPS\BIN\METAFLAC --set-tag=ARTIST=DOS64 W2.FLA' 'C:\APPS\BIN\METAFLAC --show-tag=ARTIST W2.FLA > AUX') &&
    clang+=('CALL CLANG++ -o FL.EXE FLACTEST.CPP -lFLAC++ -lFLAC -logg >& AUX' 'FL KEEP > AUX') && built+=('B\FL KEEP > AUX')
# libopus is checked with opusfile, which reads what it encodes.
want opusfile && host+=('C:\TESTS\OPTEST KEEP > AUX') &&
    clang+=('CLANG -o OP.EXE OPTEST.C -IC:\DEV\INCLUDE\OPUS -lopusfile -lopus -logg -lm >& AUX' 'OP KEEP > AUX') &&
    built+=('B\OP KEEP > AUX')
want dr_libs && host+=('C:\TESTS\DRTEST > AUX') &&
    clang+=('CLANG -o DR.EXE DRTEST.C -lm >& AUX' 'DR > AUX') && built+=('B\DR > AUX')
want libxmp && host+=('C:\TESTS\XMPTEST T.XM T.ITZ T.FCH > AUX') &&
    clang+=('CLANG -o XM.EXE XMPTEST.C -lxmp -lm >& AUX' 'XM T.XM T.ITZ T.FCH > AUX') && built+=('B\XM T.FCH > AUX')
want physfs && host+=('C:\TESTS\PFSTEST T.ZIP T.7Z > AUX'
    'ECHO quit | C:\DEV\BIN\TEST_PHYSFS >& AUX' 'ECHO. > AUX') &&
    clang+=('CLANG -o PF.EXE PHYSFSTEST.C -lphysfs >& AUX' 'PF T.ZIP > AUX') && built+=('B\PF T.7Z > AUX')
want tinygl && host+=('C:\TESTS\TGLTEST > AUX'
    'CLANG -o GEARS.EXE C:\DEV\DOCS\TINYGL\gears.c C:\DEV\DOCS\TINYGL\dos64.c -lTinyGL -lm >& AUX'
    'GEARS 20 && ECHO gears drew its frames > AUX') &&
    clang+=('CLANG -o TG.EXE TINYGLTEST.C -lTinyGL -lm >& AUX' 'TG > AUX') && built+=('B\TG > AUX')
want box2d && host+=('C:\TESTS\BOX2D > AUX' 'C:\TESTS\B2SUITE >& AUX') &&
    clang+=('CLANG -o B2.EXE BOX2DTEST.C -lbox2d -lm >& AUX' 'B2 > AUX') && built+=('B\B2 > AUX')
want libnghttp2 && host+=('C:\TESTS\NGHTTP2 > AUX') &&
    clang+=('CLANG -o NG.EXE NGHTTP2.C -lnghttp2 >& AUX' 'NG > AUX') && built+=('B\NG > AUX')
want chipmunk2d && host+=('C:\TESTS\CHIPMUNK >& AUX') &&
    clang+=('CLANG -o CH.EXE CHIPMUNKTEST.C -lchipmunk -lm >& AUX' 'CH >& AUX') && built+=('B\CM >& AUX')
want speexdsp && host+=('C:\TESTS\SPXTEST > AUX') &&
    clang+=('CLANG -o SX.EXE SPXTEST.C -lspeexdsp -lm >& AUX' 'SX > AUX') && built+=('B\SX > AUX')
want fluidsynth && host+=('C:\TESTS\FSTEST C:\BZ\T.SF2 KEEP > AUX'
    'C:\DEV\BIN\FLUIDSYNTH -ni -q C:\BZ\T.SF2 T.MID >& AUX'
    'C:\DEV\BIN\FLUIDSYNTH -ni -q -F P.RAW -O s16 -T raw C:\BZ\T.S?2 *.MID >& AUX' 'C:\TESTS\FSTEST /R P.RAW > AUX'
    'C:\DEV\BIN\FLUIDSYNTH -q -f C:\BZ\FS.CFG C:\BZ\T.SF2 < C:\BZ\FS.IN >& AUX') &&
    clang+=('CALL CLANG++ -o FS.EXE -x c FLUIDSYNTHTEST.C -x none -lfluidsynth -lm >& AUX' 'FS C:\BZ\T.SF2 > AUX') &&
    built+=('B\FS C:\BZ\T.SF2 > AUX')
want libmt32emu && host+=('C:\TESTS\MT32TEST > AUX') &&
    clang+=('CALL CLANG++ -o MT.EXE -x c MT32TEST.C -x none -lmt32emu >& AUX' 'MT > AUX') && built+=('B\MT > AUX')
want sdl2 && host+=('C:\TESTS\SDL2TEST > AUX') &&
    clang+=('CLANG -o SD.EXE SDL2TEST.C -lSDL2 -lm >& AUX' 'SD > AUX') && built+=('B\SD > AUX')
want sdl3 && host+=('C:\TESTS\SDL3TEST > AUX') &&
    clang+=('CLANG -o S3.EXE SDL3TEST.C -lSDL3 -lm >& AUX' 'S3 > AUX') && built+=('B\S3 > AUX')
# The viewers expand their wildcards themselves; SHOWIMAGE writes the picture it showed, for the test to compare.
want sdl2_image && host+=('C:\TESTS\SDL2IMG C:\BZ\IMG > AUX'
    'C:\DEV\BIN\SHOWIMAGE -save SHOWN.PNG -quit C:\BZ\IMG\*.pcx >& AUX'
    'C:\TESTS\SDL2IMG C:\BZ\IMG SHOWN.PNG > AUX' 'C:\DEV\BIN\SHOWANIM -once C:\BZ\IMG\*.gif >& AUX'
    'ECHO SHOWANIM %? > AUX') &&
    clang+=('CALL CLANG++ -o SI.EXE -x c SDL2IMAGETEST.C -x none -lSDL2_image -lSDL2 -lavif -ldav1d -laom -lwebpdemux -lwebp -lsharpyuv -lpng -ljpeg -lz -lm >& AUX'
        'SI C:\BZ\IMG > AUX') && built+=('B\SI C:\BZ\IMG > AUX')
want sdl3_image && host+=('C:\TESTS\SDL3IMG C:\BZ\IMG3 > AUX'
    'C:\DEV\BIN\SHOWIMAGE3 -save SHOWN3.PNG -quit C:\BZ\IMG3\*.pcx >& AUX'
    'C:\TESTS\SDL3IMG C:\BZ\IMG3 SHOWN3.PNG > AUX' 'C:\DEV\BIN\SHOWANIM3 -once C:\BZ\IMG3\*.gif >& AUX'
    'ECHO SHOWANIM3 %? > AUX') &&
    clang+=('CALL CLANG++ -o I3.EXE -x c SDL3IMAGETEST.C -x none -lSDL3_image -lSDL3 -lavif -ldav1d -laom -lwebpmux -lwebpdemux -lwebp -lsharpyuv -lpng -ljpeg -lz -lm >& AUX'
        'I3 C:\BZ\IMG3 > AUX') && built+=('B\S3I C:\BZ\IMG3 > AUX')
want sdl2_mixer && host+=('C:\TESTS\SDL2MIX C:\BZ\MIX C:\BZ\T.SF2 > AUX'
    'C:\DEV\BIN\PLAYWAVE C:\BZ\MIX\TONE.W?V >& AUX' 'C:\DEV\BIN\PLAYMUS C:\BZ\MIX\*.OGG >& AUX'
    'ECHO PLAYMUS %? > AUX') &&
    clang+=('CALL CLANG++ -o MX.EXE -x c SDL2MIXERTEST.C -x none -lSDL2_mixer -lSDL2 -lopusfile -lopus -lvorbisfile -lvorbis -lFLAC -logg -lxmp -lfluidsynth -lm >& AUX'
        'MX C:\BZ\MIX C:\BZ\T.SF2 > AUX') && built+=('B\SM C:\BZ\MIX C:\BZ\T.SF2 > AUX')
want sdl3_mixer && host+=('C:\TESTS\SDL3MIX C:\BZ\MIX C:\BZ\T.SF2 > AUX') &&
    clang+=('CALL CLANG++ -o M3.EXE -x c SDL3MIXERTEST.C -x none -lSDL3_mixer -lSDL3 -lopusfile -lopus -lvorbisfile -lvorbis -lFLAC -logg -lxmp -lfluidsynth -lm >& AUX'
        'M3 C:\BZ\MIX C:\BZ\T.SF2 > AUX') && built+=('B\S3M C:\BZ\MIX C:\BZ\T.SF2 > AUX')
# SDL_net's tests talk to a peer on the host, and listen on port 7000, which QEMU forwards from the host.
nic=()
forwards=
peers=()
trap '[ "${#peers[@]}" = 0 ] || kill "${peers[@]}" 2>/dev/null' EXIT

# Waits for the peer started last to write its ports to $1.
peer_started() {
    peers+=("$!")

    for _ in $(seq 100); do
        [ -s "$1" ] && break
        sleep 0.1
    done
}

if want sdl2_net || want sdl3_net; then
    rm -f "$state/$name-peer"
    python3 -I "$root/tests/lemu/sdk-libraries/sdl2-net-peer.py" "$state/$name-peer" &
    peer_started "$state/$name-peer"
    read -r peer_udp peer_tcp forwarded <"$state/$name-peer" || exit 1
    forwards+=",hostfwd=tcp:127.0.0.1:$forwarded-:7000"
    net_args="10.0.2.2 $peer_udp $peer_tcp 7000"
fi

# libcurl's test talks to HTTP, HTTPS and FTP servers on the host, whose FTP connects to port 7001 in active mode.
if want libcurl; then
    rm -f "$state/$name-curl"
    node "$root/tests/lemu/sdk-libraries/curl-peer.js" "$state/$name-curl" "$state/$name-certs" &
    peer_started "$state/$name-curl"
    read -r curl_http curl_https curl_ftp curl_fingerprint curl_forwarded <"$state/$name-curl" || exit 1
    forwards+=",hostfwd=tcp:127.0.0.1:$curl_forwarded-:7001"
    curl_args="10.0.2.2 $curl_http $curl_https $curl_ftp C:\\BZ\\CA.PEM $curl_fingerprint 10.0.2.15 7001"
fi

# libssh2's test logs into an OpenSSH server on the host, with the client keys the server's script makes.
if want libssh2; then
    rm -f "$state/$name-ssh"
    "$root/tests/lemu/sdk-libraries/ssh-peer.sh" "$state/$name-ssh" "$state/$name-sshd" &
    peer_started "$state/$name-ssh"
    read -r ssh_port ssh_fingerprint ssh_user ssh_directory <"$state/$name-ssh" || exit 1
    ssh_args="10.0.2.2 $ssh_port $ssh_user $ssh_fingerprint PLAIN.KEY PLAIN.PUB WIDE.KEY LOCKED.KEY \"dos64 passphrase\" $ssh_directory"
    # QEMU's network is there without a forwarded port.
    [ -n "$forwards" ] || nic=(-nic user,model=virtio-net-pci)
fi

[ -z "$forwards" ] || nic=(-nic "user,model=virtio-net-pci$forwards")
want sdl2_net && host+=("C:\\TESTS\\SDL2NET $net_args > AUX") &&
    clang+=('CLANG -o SN.EXE SDL2NETTEST.C -lSDL2_net -lSDL2 -lm >& AUX' "SN $net_args > AUX") &&
    built+=("B\\SN $net_args > AUX")
want sdl3_net && host+=("C:\\TESTS\\SDL3NET $net_args > AUX" 'C:\DEV\BIN\GET-LOCAL-ADDRS >& AUX'
    'C:\DEV\BIN\RESOLVE-HOSTNAMES 10.0.2.2 >& AUX') &&
    clang+=('CLANG -o N3.EXE SDL3NETTEST.C -lSDL3_net -lSDL3 -lm >& AUX' "N3 $net_args > AUX") &&
    built+=("B\\S3N $net_args > AUX")
want libcurl && host+=("C:\\TESTS\\CURLTEST $curl_args > AUX") &&
    clang+=('CALL CLANG -o CT.EXE CURLTEST.C -lcurl -lnghttp2 -ldos64tls -lmbedtls -lmbedx509 -lmbedcrypto -lzstd -lbrotlidec -lbrotlicommon -lz >& AUX'
        "CT $curl_args > AUX") && built+=("B\\CT $curl_args > AUX")
want libssh2 && host+=("C:\\TESTS\\SSH2TEST $ssh_args > AUX") &&
    clang+=('CALL CLANG -o SS.EXE SSH2TEST.C -lssh2 -lmbedcrypto -leverest -lp256m -lz >& AUX'
        "SS $ssh_args > AUX") && built+=("B\\SH $ssh_args > AUX")
want googletest && host+=('C:\TESTS\GTEST > AUX') &&
    clang+=('CALL CLANG++ -o GT.EXE GTESTTEST.CPP -lgmock -lgtest >& AUX' 'GT > AUX') && built+=('B\GT > AUX')
want unity && host+=('C:\TESTS\UNITYT > AUX' 'C:\TESTS\UNITYF > AUX') &&
    clang+=('CLANG -o UT.EXE UNITYTEST.C -lunity >& AUX' 'UT > AUX'
        'CLANG -o UF.EXE UNITYFIXTURE.C -lunity >& AUX' 'UF > AUX') && built+=('B\UT > AUX' 'B\UF > AUX')
# CURL.EXE, the CURL package's program, against the same servers.
if want libcurl; then
    web="http://10.0.2.2:$curl_http"
    secure="--resolve dos64test.local:$curl_https:10.0.2.2 https://dos64test.local:$curl_https/hello"
    files="ftp://dos64:secret@10.0.2.2:$curl_ftp"
    curl='C:\APPS\BIN\CURL'
    host+=("$curl -V > AUX"
        "$curl -sS -o CG.BIN $web/big" 'FC /B CG.BIN BIG.REF > NUL && ECHO curl downloads to a file > AUX'
        "$curl -sS $web/big > CR.BIN" 'FC /B CR.BIN BIG.REF > NUL && ECHO curl writes bytes as they come > AUX'
        "$curl -sS -O $web/big" 'FC /B big BIG.REF > NUL && ECHO curl names the file by the URL > AUX'
        "$curl -sS -Z -o P1.BIN $web/big -o P2.BIN $web/big"
        'FC /B P1.BIN BIG.REF > NUL && FC /B P2.BIN BIG.REF > NUL && ECHO curl downloads two at once > AUX'
        "$curl -sS --create-dirs -o C:\\BZ\\CUD\\A\\H.TXT $web/hello"
        'IF EXIST C:\BZ\CUD\A\H.TXT ECHO curl makes the directories > AUX'
        "$curl -sS -o NUL -c C:\\BZ\\CUD\\A\\J.TXT $web/hello" 'FIND "taken" C:\BZ\CUD\A\J.TXT > AUX'
        "$curl -sS -T - $web/echo < CA.PEM > EC.PEM" 'FC /B EC.PEM CA.PEM > NUL && ECHO curl sends its input > AUX'
        "$curl -sS -d posted=by-curl $web/echo > AUX" "ECHO. > AUX"
        "$curl -sS -i --cacert CA.PEM $secure > HS.TXT" 'FIND "HTTP/2 200" HS.TXT > AUX'
        "$curl -sS -o NUL $secure >& AUX" 'ECHO curl refuses with %? > AUX'
        "$curl -sS -T CA.PEM $files/UP.PEM" "$curl -sS -o UP.PEM $files/UP.PEM"
        'FC /B UP.PEM CA.PEM > NUL && ECHO curl uploads and downloads over FTP > AUX'
        "$curl -sS --ssl-reqd --cacert CA.PEM --resolve dos64test.local:$curl_ftp:10.0.2.2 -o FS.BIN ftp://dos64:secret@dos64test.local:$curl_ftp/BIG.BIN"
        'FC /B FS.BIN BIG.REF > NUL && ECHO curl downloads over FTPS > AUX'
        "$curl -sS -P 10.0.2.15:7001-7001 -o FA.BIN $files/BIG.BIN"
        'FC /B FA.BIN BIG.REF > NUL && ECHO curl downloads in active mode > AUX'
        "$curl -M > MAN.TXT" 'FIND "ALL OPTIONS" MAN.TXT > AUX'
        "$curl http://10.0.2.2:1/ >& AUX" 'ECHO curl fails with %? > AUX')
fi
want sdl2_ttf && host+=('C:\TESTS\SDL2TTF C:\BZ\ARIMO.TTF > AUX') &&
    clang+=('CALL CLANG++ -o TF.EXE -x c SDL2TTFTEST.C -x none -lSDL2_ttf -lSDL2 -lharfbuzz -lfreetype -lpng -lbrotlidec -lbrotlicommon -lz -lm >& AUX'
        'TF C:\BZ\ARIMO.TTF > AUX') && built+=('B\TF C:\BZ\ARIMO.TTF > AUX')
want sdl3_ttf && host+=('C:\TESTS\SDL3TTF C:\BZ\ARIMO.TTF > AUX' 'C:\DEV\BIN\SHOWFONT --dump C:\BZ\ARIMO.TTF >& AUX'
    'IF EXIST glyph-65.bmp ECHO SHOWFONT drew its glyphs > AUX') &&
    clang+=('CALL CLANG++ -o T3.EXE -x c SDL3TTFTEST.C -x none -lSDL3_ttf -lSDL3 -lharfbuzz -lfreetype -lpng -lbrotlidec -lbrotlicommon -lz -lm >& AUX'
        'T3 C:\BZ\ARIMO.TTF > AUX') && built+=('B\S3T C:\BZ\ARIMO.TTF > AUX')
want minizip && host+=('C:\TESTS\MZTEST KEEP > AUX') &&
    clang+=('MD MZ'
        'CLANG -o MZ.EXE MZTEST.C -IC:\DEV\INCLUDE\MINIZIP -lminizip -lbz2 -llzma -lzstd -lmbedcrypto -lz >& AUX'
        'CD MZ' '..\MZ > AUX' 'CD ..') && built+=('CD MZ' '..\B\MZ > AUX' 'CD ..')
# The XZ package's programs, which come with liblzma's check.
want liblzma && host+=('C:\TESTS\LZMATEST KEEP > AUX'
    'COPY C:\TESTS\LZMATEST.EXE X.BIN > NUL' 'C:\APPS\BIN\XZ -k X.BIN'
    'C:\APPS\BIN\XZDEC < X.BIN.xz > X.OUT' 'FC /B X.OUT X.BIN > NUL && ECHO xz keeps its input and xzdec expands it > AUX'
    'C:\APPS\BIN\XZ -c < X.BIN > Y.xz' 'C:\APPS\BIN\XZCAT Y.xz > Y.OUT'
    'FC /B Y.OUT X.BIN > NUL && ECHO xz reads and writes redirected data > AUX'
    'COPY X.BIN W.BIN > NUL' 'C:\APPS\BIN\XZ W.BIN'
    'IF NOT EXIST W.BIN IF EXIST W.BIN.xz ECHO xz replaces its input > AUX'
    'C:\APPS\BIN\UNXZ W.BIN.xz' 'FC /B W.BIN X.BIN > NUL && ECHO unxz brings it back > AUX'
    'C:\APPS\BIN\LZMA -c < X.BIN > X.lzma' 'C:\APPS\BIN\LZMADEC < X.lzma > L.OUT'
    'FC /B L.OUT X.BIN > NUL && ECHO lzmadec expands what lzma wrote > AUX'
    'C:\APPS\BIN\LZMAINFO X.lzma >& AUX' 'C:\APPS\BIN\XZ -l X?.BIN.xz Y.xz >& AUX') &&
    clang+=('CLANG -o LZ.EXE LZMATEST.C -llzma >& AUX' 'LZ > AUX') && built+=('B\LZ > AUX')
# liblz4's program, by its three names: a file, redirected data, wildcards and a directory's files.
want liblz4 && host+=('C:\TESTS\LZ4TEST KEEP > AUX'
    'COPY C:\TESTS\LZ4TEST.EXE F.BIN > NUL' 'C:\DEV\BIN\LZ4 -q F.BIN F.BIN.lz4'
    'C:\DEV\BIN\UNLZ4 -q F.BIN.lz4 F.OUT' 'FC /B F.OUT F.BIN > NUL && ECHO unlz4 expands what lz4 wrote > AUX'
    'C:\DEV\BIN\LZ4 -c < F.BIN > G.lz4' 'C:\DEV\BIN\LZ4CAT G.lz4 > G.OUT'
    'FC /B G.OUT F.BIN > NUL && ECHO lz4 reads and writes redirected data > AUX'
    'MD F' 'MD F\S' 'COPY F.BIN F\A.BIN > NUL' 'COPY F.BIN F\S\B.BIN > NUL' 'C:\DEV\BIN\LZ4 -q -r -m --rm F'
    'IF NOT EXIST F\A.BIN IF EXIST F\S\B.BIN.lz4 ECHO lz4 takes a directory > AUX'
    'C:\DEV\BIN\LZ4 -d -q -m F\*.lz4 F\S\*.lz4'
    'FC /B F\S\B.BIN F.BIN > NUL && ECHO lz4 takes wildcards > AUX') &&
    clang+=('CLANG -o L4.EXE LZ4TEST.C -llz4 >& AUX' 'L4 KEEP > AUX') && built+=('B\L4 KEEP > AUX')
want liblzo && host+=('C:\TESTS\LZOTEST > AUX') &&
    clang+=('CLANG -o LO.EXE LZOTEST.C -llzo2 >& AUX' 'LO > AUX') && built+=('B\LO > AUX')
# Brotli's program: files its wildcards name, and redirected data.
want brotli && host+=('C:\TESTS\BRTEST KEEP > AUX'
    'COPY C:\TESTS\BRTEST.EXE H1.BIN > NUL' 'COPY H1.BIN H2.BIN > NUL' 'C:\DEV\BIN\BROTLI --rm H?.BIN'
    'IF NOT EXIST H1.BIN IF EXIST H2.BIN.br ECHO brotli takes wildcards > AUX'
    'C:\DEV\BIN\BROTLI -d H2.BIN.br' 'C:\DEV\BIN\BROTLI -c < H2.BIN > H.br' 'C:\DEV\BIN\BROTLI -d -c < H.br > H.OUT'
    'FC /B H.OUT C:\TESTS\BRTEST.EXE > NUL && ECHO brotli reads and writes redirected data > AUX') &&
    clang+=('CLANG -o BR.EXE BRTEST.C -lbrotlienc -lbrotlidec -lbrotlicommon >& AUX' 'BR KEEP > AUX') &&
    built+=('B\BR KEEP > AUX')
# libarchive's programs: bsdtar archives a directory and a wildcard, appends, extracts in another directory and pipes,
# bsdcpio takes names from redirected input and copies them, bsdcat expands, and bsdunzip takes bsdtar's ZIP and password.
want libarchive && host+=('MD AT AT\SUB AX AU AC AP' 'COPY C:\COMMAND.COM AT\A.BIN > NUL'
    'COPY C:\COMMAND.COM AT\SUB\B.BIN > NUL' 'C:\DEV\BIN\BSDTAR -czf AT.TGZ AT >& AUX'
    'C:\DEV\BIN\BSDTAR -tvf AT.TGZ >& AUX' 'C:\DEV\BIN\BSDTAR -xf AT.TGZ -C C:\BZ\AX >& AUX'
    'FC /B AX\AT\SUB\B.BIN C:\COMMAND.COM > NUL && ECHO bsdtar extracts what it archived > AUX'
    'IF EXIST AT.TGZ ECHO bsdtar leaves the current directory as it was > AUX'
    'C:\DEV\BIN\BSDTAR -cf AW.TAR AT\*.BIN >& AUX' 'C:\DEV\BIN\BSDTAR -rf AW.TAR AT\SUB\B.BIN >& AUX'
    'C:\DEV\BIN\BSDTAR -uf AW.TAR AT\A.BIN >& AUX' 'ECHO TAR-APPENDED > AUX' 'C:\DEV\BIN\BSDTAR -tf AW.TAR >& AUX'
    'C:\DEV\BIN\BSDTAR -xOf AW.TAR AT/SUB/B.BIN > AO.BIN'
    'FC /B AO.BIN C:\COMMAND.COM > NUL && ECHO bsdtar writes a file to redirected output > AUX'
    'ECHO TAR-PIPED > AUX' 'C:\DEV\BIN\BSDTAR -cJf - AT\SUB | C:\DEV\BIN\BSDTAR -tf - >& AUX'
    'C:\DEV\BIN\BSDCAT AT.TGZ > AT.TAR' 'ECHO CAT-EXPANDED > AUX' 'C:\DEV\BIN\BSDTAR -tf AT.TAR >& AUX'
    'ECHO AT\A.BIN> NAMES.LST' 'ECHO AT\SUB\B.BIN>> NAMES.LST'
    'C:\DEV\BIN\BSDCPIO -o -H newc < NAMES.LST > AT.CPIO' 'ECHO CPIO-LIST > AUX'
    'C:\DEV\BIN\BSDCPIO -itv < AT.CPIO >& AUX' 'CD AC' 'C:\DEV\BIN\BSDCPIO -id < C:\BZ\AT.CPIO >& AUX' 'CD C:\BZ'
    'FC /B AC\AT\SUB\B.BIN C:\COMMAND.COM > NUL && ECHO bsdcpio extracts what it archived > AUX'
    'C:\DEV\BIN\BSDCPIO -pd AP < NAMES.LST >& AUX'
    'FC /B AP\AT\SUB\B.BIN C:\COMMAND.COM > NUL && ECHO bsdcpio copies a list of files > AUX'
    'C:\DEV\BIN\BSDTAR -a -cf AT.ZIP --options zip:encryption=aes256 --passphrase secret AT >& AUX'
    'C:\DEV\BIN\BSDUNZIP -P secret -d AU AT.ZIP >& AUX'
    'FC /B AU\AT\SUB\B.BIN C:\COMMAND.COM > NUL && ECHO bsdunzip extracts an encrypted ZIP > AUX'
    'ECHO secret| C:\DEV\BIN\BSDTAR -xOf AT.ZIP AT/A.BIN > AQ.BIN'
    'FC /B AQ.BIN C:\COMMAND.COM > NUL && ECHO bsdtar asks for a password > AUX')
want libarchive && host+=('C:\TESTS\ARCTEST > AUX') &&
    clang+=('CLANG -o AR.EXE ARCTEST.C -larchive -lz -lbz2 -llzma -llz4 -lzstd -lmbedcrypto -lexpat >& AUX'
        'AR > AUX') && built+=('B\AR KEEP > AUX')
# PCRE2's programs: a directory searched for a pattern that ends DOS's and UNIX's lines, a wildcard, a name to include,
# redirected input, and upstream's first test of pcre2test.
want pcre2 && host+=('C:\DEV\BIN\PCRE2GREP -r "a$" PG >& AUX' 'C:\DEV\BIN\PCRE2GREP -c beta PG\*.TXT >& AUX'
    'C:\DEV\BIN\PCRE2GREP -r --include=B.TXT two PG >& AUX' 'C:\DEV\BIN\PCRE2GREP -o "al\w+" < PG\A.TXT >& AUX'
    'C:\DEV\BIN\PCRE2TEST -q PCRE1.IN PCRE1.OUT >& AUX'
    'FC PCRE1.OUT PCRE1.EXP > NUL && ECHO pcre2test gives its first test results > AUX') &&
    host+=('C:\TESTS\PCRETEST > AUX' 'C:\TESTS\PCREJIT > AUX') &&
    clang+=('CLANG -o PC.EXE PCRETEST.C -lpcre2-8 -lpcre2-32 >& AUX' 'PC > AUX') && built+=('B\PC > AUX')
# Expat's program: wildcards, an external entity named beside its document, canonical output and a refused one.
want expat && host+=('MD XO' 'C:\DEV\BIN\XMLWF -x -d C:\BZ\XO C:\BZ\G?.XML >& AUX'
    'FC /B XO\G1.XML G1.CAN > NUL && IF EXIST XO\G2.XML ECHO xmlwf writes the canonical form > AUX'
    'C:\DEV\BIN\XMLWF < BAD.XML >& AUX') &&
    host+=('SET EXPAT_ENTROPY_DEBUG=1' 'C:\TESTS\EXPTEST >& AUX' 'SET EXPAT_ENTROPY_DEBUG='
    'C:\TESTS\EXPSUITE >& AUX') &&
    clang+=('CLANG -o EX.EXE EXPTEST.C -lexpat >& AUX' 'EX > AUX') && built+=('B\EX > AUX')
want cjson && host+=('C:\TESTS\CJSONTEST >& AUX' 'CD C:\CJSON' "${cjson_run[@]}" 'CD C:\BZ') &&
    clang+=('CLANG -o CJ.EXE CJSONTEST.C -IC:\DEV\INCLUDE\CJSON -lcjson_utils -lcjson -lm >& AUX' 'CJ > AUX') &&
    built+=('B\CJ > AUX')
want inih && host+=('C:\TESTS\INITEST >& AUX' 'C:\TESTS\INIRTEST >& AUX' "${inih_run[@]}" 'CD C:\BZ') &&
    clang+=('CLANG -o INI.EXE INITEST.C -linih >& AUX' 'INI > AUX'
        'CALL CLANG++ -o INIR.EXE INIRTEST.CPP -lINIReader -linih >& AUX' 'INIR > AUX') &&
    built+=('B\INI > AUX' 'B\INIR > AUX')
want pdcurses && host+=('C:\TESTS\CURSESTEST >& AUX') &&
    clang+=('CLANG -o CU.EXE CURSESTEST.C -lpdcurses >& AUX' 'CU > AUX') && built+=('B\CU > AUX')
# libpng's programs: a wildcard's file through pngfix, and a wrong iTXt length mended from redirected input.
want libpng && host+=('CD C:\PNG' 'C:\DEV\BIN\PNGFIX --out=C:\BZ\FIX.PNG pngtest.pn? >& AUX'
    'FC /B pngtest.png C:\BZ\FIX.PNG > NUL && ECHO pngfix keeps a good image > AUX' 'CD C:\BZ'
    'C:\DEV\BIN\PNG-FIX-ITXT < ITXT.BAD > ITXT.OUT'
    'FC /B ITXT.OUT ITXT.PNG > NUL && ECHO png-fix-itxt mends a length > AUX') &&
    host+=('C:\TESTS\PNGCHECK >& AUX' "${png_run[@]}" 'CD C:\BZ') &&
    clang+=('CLANG -o PG.EXE PNGCHECK.C -lpng -lz -lm >& AUX' 'PG > AUX') && built+=('B\PG > AUX')
want giflib && host+=('C:\\TESTS\\GIFCHECK >& AUX' 'CD C:\\GIF' 'CALL GT.BAT' 'ECHO gif tests run > AUX'
    'CD C:\\BZ') &&
    clang+=('CLANG -o GF.EXE GIFCHECK.C -lgif >& AUX' 'GF > AUX') && built+=('B\\GF > AUX')
# libwebp's tools: PNG, JPEG and GIF images in, redirected data, frames named with a wildcard, and what they report.
want libwebp && host+=('CD C:\WT'
    'C:\DEV\BIN\CWEBP -quiet -lossless -o - -- - < F1.PNG > A.WEBP'
    'C:\DEV\BIN\DWEBP -quiet -ppm -o - -- - < A.WEBP > A.PPM'
    'FC /B A.PPM F1.PPM > NUL && ECHO cwebp and dwebp keep every pixel > AUX'
    'C:\DEV\BIN\CWEBP -quiet J.JPG -o J.WEBP >& AUX' 'C:\DEV\BIN\WEBPINFO J.WEBP >& AUX'
    'C:\DEV\BIN\IMG2WEBP -lossless -o M.WEBP F?.PNG >& NUL' 'C:\DEV\BIN\WEBPMUX -info M.WEBP >& AUX'
    'C:\DEV\BIN\GIF2WEBP -quiet G.GIF -o G.WEBP >& AUX' 'C:\DEV\BIN\WEBPMUX -info G.WEBP >& AUX'
    'CD C:\BZ') &&
    host+=('C:\\TESTS\\WEBPCHEK >& AUX' 'CD C:\\WEBP' 'CALL WT.BAT' 'ECHO webp tests run > AUX'
    'CD C:\\BZ') &&
    clang+=('CLANG -o WP.EXE WEBPCHECK.C -IC:\\DEV\\INCLUDE\\WEBP -lwebpmux -lwebpdemux -lwebp -lsharpyuv -lm >& AUX'
        'WP > AUX') &&
    built+=('B\\WP > AUX')
want libjpeg && host+=('C:\TESTS\JPEGCHEK >& AUX' 'CD C:\JPEG' 'CALL JT.BAT' 'ECHO jpeg tests run > AUX'
    # Its programs' standard input and output, redirected, are binary.
    'C:\DEV\BIN\DJPEG -ppm IMAGES\testorig.jpg > P.PPM' 'C:\DEV\BIN\DJPEG -ppm -outfile Q.PPM IMAGES\testorig.jpg'
    'FC /B P.PPM Q.PPM > NUL && ECHO djpeg writes a redirected image > AUX'
    'C:\DEV\BIN\CJPEG < Q.PPM > C1.JPG' 'C:\DEV\BIN\CJPEG -outfile C2.JPG Q.PPM'
    'FC /B C1.JPG C2.JPG > NUL && ECHO cjpeg reads and writes redirected images > AUX'
    'C:\DEV\BIN\JPEGTRAN < C1.JPG > T1.JPG' 'C:\DEV\BIN\JPEGTRAN -outfile T2.JPG C1.JPG'
    'FC /B T1.JPG T2.JPG > NUL && ECHO jpegtran does so too > AUX'
    'C:\DEV\BIN\WRJPGCOM -comment rewritten C1.JPG > W1.JPG' 'C:\DEV\BIN\WRJPGCOM -comment rewritten < C1.JPG > W2.JPG'
    'FC /B W1.JPG W2.JPG > NUL && C:\DEV\BIN\RDJPGCOM < W2.JPG > AUX'
    'C:\DEV\BIN\TJBENCH Q.PPM 95 -benchtime 0.01 -warmup 0 -nowrite >& OUT.TXT && ECHO tjbench runs > AUX'
    'CD C:\BZ') &&
    clang+=('CLANG -o JP.EXE JPEGCHECK.C -lturbojpeg -ljpeg -lz >& AUX' 'JP > AUX') && built+=('B\JP > AUX')
want libdav1d && host+=('CD C:\\AV1' 'C:\\TESTS\\DAV1DCHK >& AUX'
    'C:\\DEV\\BIN\\DAV1D -q --threads 4 -i S8.IVF -o S8.MD5 >& AUX'
    'C:\\DEV\\BIN\\DAV1D -q --threads 4 -i S10.IVF -o S10.MD5 >& AUX'
    'C:\\DEV\\BIN\\DAV1D -q --cpumask 0 -i S8.IVF -o C8.MD5 >& AUX'
    'C:\\DEV\\BIN\\DAV1D -q --cpumask 0 -i S10.IVF -o C10.MD5 >& AUX' 'CD C:\\BZ') &&
    clang+=('CLANG -o DV.EXE DAV1DCHECK.C -ldav1d >& AUX' 'CD C:\\AV1' 'C:\\BZ\\DV > AUX' 'CD C:\\BZ') &&
    built+=('CD C:\\AV1' 'C:\\BZ\\B\\DV > AUX' 'CD C:\\BZ')
want libaom && host+=('CD C:\\AV1' 'C:\\TESTS\\AOMCHECK >& AUX'
    'C:\\DEV\\BIN\\AOMDEC --rawvideo --md5 --threads=4 -o OUT S8.IVF > A8.MD5'
    'C:\\DEV\\BIN\\AOMDEC --rawvideo --md5 -o OUT S10.IVF > A10.MD5'
    'C:\\DEV\\BIN\\AOMDEC --rawvideo -o - S8.IVF > R8.YUV'
    'C:\\DEV\\BIN\\AOMENC --cpu-used=8 --threads=4 -o E.IVF E.Y4M >& AUX'
    'C:\\DEV\\BIN\\AOMENC --cpu-used=8 --threads=4 --passes=1 -o F.IVF - < E.Y4M >& AUX'
    'C:\\DEV\\BIN\\AOMDEC --rawvideo --md5 -o OUT E.IVF > E.MD5'
    'C:\\DEV\\BIN\\AOMDEC --rawvideo --md5 -o OUT F.IVF > F.MD5' 'CD C:\\BZ') &&
    clang+=('CLANG -o AO.EXE AOMCHECK.C -laom -lm >& AUX' 'CD C:\\AV1' 'C:\\BZ\\AO > AUX' 'CD C:\\BZ') &&
    built+=('CD C:\\AV1' 'C:\\BZ\\B\\AO > AUX' 'CD C:\\BZ')
# libde265's program: the sample stream to a file, and from redirected input to redirected output.
want libde265 && host+=('CD C:\HEIF' 'C:\DEV\BIN\DEC265 -t 4 -o DEC265.YUV girlshy.h265 >& AUX'
    'C:\DEV\BIN\DEC265 -q -o - - < girlshy.h265 > PIPED.YUV'
    'FC /B PIPED.YUV DEC265.YUV > NUL && ECHO dec265 decodes redirected data > AUX' 'CD C:\BZ') &&
    host+=('CD C:\\HEIF' 'C:\\TESTS\\DE265CHK >& AUX' 'CD C:\\BZ') &&
    clang+=('CALL CLANG++ -o DE.EXE DE265CHECK.CPP -lde265 >& AUX' 'CD C:\\HEIF' 'C:\\BZ\\DE > AUX' 'CD C:\\BZ') &&
    built+=('CD C:\\HEIF' 'C:\\BZ\\B\\DE > AUX' 'CD C:\\BZ')
want libkvazaar && host+=('CD C:\\AV1' 'C:\\TESTS\\KVZCHECK >& AUX'
    'C:\\DEV\\BIN\\KVAZAAR --lossless --threads 4 -i E.Y4M -o K.HVC >& AUX'
    'C:\\DEV\\BIN\\KVAZAAR --lossless --input-res 176x144 -i - -o - < E.YUV > P.HVC' 'CD C:\\BZ') &&
    clang+=('CALL CLANG++ -DKVZ_STATIC_LIB -o KV.EXE -x c KVZCHECK.C -x none -lkvazaar -lde265 >& AUX' 'KV > AUX') &&
    built+=('B\\KV > AUX')
want libavif && host+=('CD C:\\AV1' 'C:\\TESTS\\AVIFCHCK >& AUX'
    'C:\\DEV\\BIN\\AVIFENC --lossless --jobs 4 I1.PNG I.AVIF >& AUX'
    'C:\\DEV\\BIN\\AVIFDEC --jobs 4 I.AVIF O.PNG >& AUX'
    'C:\\DEV\\BIN\\AVIFENC -q 100 --stdin S.AVIF < E.Y4M >& AUX'
    'C:\\DEV\\BIN\\AVIFDEC --codec aom --index all S.AVIF S.Y4M >& AUX'
    'C:\\DEV\\BIN\\AVIFGAINMAPUTIL combine I1.PNG I2.PNG G.AVIF >& AUX'
    'C:\\DEV\\BIN\\AVIFGAINMAPUTIL extractgainmap G.AVIF GM.PNG >& AUX' 'CD C:\\BZ') &&
    clang+=('CALL CLANG++ -o AF.EXE -x c AVIFCHECK.C -x none -lavif -ldav1d -laom -lsharpyuv -lm >& AUX' 'AF > AUX') &&
    built+=('B\\AV > AUX')
# libheif's programs: the sample HEIC described and decoded by heif-convert, its pictures encoded as HEIC and AVIF,
# one shrunk, and two images named with a wildcard put in one file.
want libheif && host+=('CD C:\HEIF' 'C:\DEV\BIN\HEIF-INFO example.heic >& AUX'
    'C:\DEV\BIN\HEIF-CONVERT example.heic EX.PNG >& AUX' 'MD PICS' 'COPY EX-1.PNG PICS\W1.PNG > NUL'
    'COPY EX-2.PNG PICS\W2.PNG > NUL' 'C:\DEV\BIN\HEIF-ENC -A -q 50 -o E.AVIF EX-1.PNG >& AUX'
    'C:\DEV\BIN\HEIF-INFO E.AVIF >& AUX' 'C:\DEV\BIN\HEIF-THUMBNAILER -s 64 E.AVIF T.PNG >& AUX'
    'C:\DEV\BIN\HEIF-ENC -q 50 -o E.HEIC T.PNG >& AUX' 'C:\DEV\BIN\HEIF-INFO E.HEIC >& AUX'
    'C:\DEV\BIN\HEIF-ENC -q 50 -o W.HEIC PICS\W?.PNG >& AUX' 'C:\DEV\BIN\HEIF-INFO W.HEIC >& AUX' 'CD C:\BZ') &&
    host+=('CD C:\\HEIF' 'C:\\TESTS\\HEIFCHEK >& AUX' 'C:\\TESTS\\HEIFSUIT --colour-mode none >& AUX'
    'ECHO heif tests two > AUX' 'C:\\TESTS\\HEIFSUI2 --colour-mode none >& AUX' 'CD C:\\BZ') &&
    clang+=('CALL CLANG++ -o HF.EXE HEIFCHECK.CPP -lheif -lde265 -lkvazaar -ldav1d -laom -ljpeg -lsharpyuv -lz >& AUX'
        'CD C:\\HEIF' 'C:\\BZ\\HF > AUX' 'CD C:\\BZ') &&
    built+=('CD C:\\HEIF' 'C:\\BZ\\B\\HF > AUX' 'CD C:\\BZ')
want libsqlite && host+=('C:\TESTS\SQLITETEST >& AUX'
    'C:\TESTS\SPEEDTST --verify --size 5 SPEED.DB >& AUX && ECHO speedtest1 passed > AUX'
    'C:\APPS\BIN\SQLITE3 SHELL.DB < SH.SQL >& AUX' 'CD C:\BZ'
    'C:\APPS\BIN\SQLITE3 SHELL.DB "SELECT count(*) + 40 AS answer FROM t" >& AUX') &&
    clang+=('CLANG -o SQ.EXE SQLITETEST.C -lsqlite3 -lm >& AUX' 'SQ >& AUX') && built+=('B\SQ >& AUX')
# libxml2's programs: a wildcard's file, redirected data, an XPath expression with a '/' and a '*', and a catalog.
want libxml2 && host+=('C:\DEV\BIN\XMLLINT --xpath "count(//*)" X?.XML >& AUX'
    'C:\DEV\BIN\XMLLINT --c14n - < X1.XML > X1.OUT' 'FC /B X1.OUT X1.CAN > NUL && ECHO xmllint writes canonical XML > AUX'
    'C:\DEV\BIN\XMLLINT --format X1.XML >& AUX'
    'C:\DEV\BIN\XMLCATALOG --noout --create CAT.XML'
    'C:\DEV\BIN\XMLCATALOG --noout --add system x.dtd file:///C:/BZ/X1.XML CAT.XML'
    'C:\DEV\BIN\XMLCATALOG CAT.XML x.dtd >& AUX') &&
    host+=('C:\TESTS\XML2TEST >& AUX' 'CD C:\XML2' 'C:\TESTS\XML2RUN >& AUX'
    'C:\TESTS\XML2PARS >& AUX && ECHO xml2pars passed > AUX' 'C:\TESTS\XML2CAT >& AUX && ECHO xml2cat passed > AUX'
    'C:\TESTS\XML2API >& AUX && ECHO xml2api passed > AUX' 'C:\TESTS\XML2CHAR >& AUX && ECHO xml2char passed > AUX'
    'C:\TESTS\XML2DICT >& AUX && ECHO xml2dict passed > AUX' 'CD C:\BZ') &&
    clang+=('CLANG -o XM.EXE XML2TEST.C -IC:\DEV\INCLUDE\LIBXML2 -lxml2 >& AUX' 'XM > AUX') && built+=('B\XM > AUX')

# PKG VERIFY's names, a few to a command line.
packages=()
[ "$full" -eq 1 ] && packages+=(SDK)

for lib in "${selected[@]}"; do
    packages+=("${lib^^}")
    [ "$lib" = libsqlite ] && packages+=(SQLITE)
    [ "$lib" = libcurl ] && packages+=(CURL)
done

verify=()

for ((first = 0; first < ${#packages[@]}; first += 6)); do
    verify+=("PKG VERIFY ${packages[*]:first:6} > AUX")
done

list=('ECHO LIB-LIST > AUX' 'PKG LIST > AUX')
tar=()
debug=()
without=()
want libbz2 && list+=('PKG OWNER C:\DEV\INCLUDE\BZLIB.H C:\DEV\LIB\LIBBZ2.A C:\DEV\LIB\LIBZ.A > AUX')
want libarchive && tar=('CMAKE -E tar tf ARCTEST.DIR\SRC.TZS >& AUX' 'CD ARCTEST.DIR'
    'CMAKE -E tar cf ..\CM.ZIP --format=zip SRC >& AUX' 'CMAKE -E tar cf ..\CM.7Z --format=7zip SRC >& AUX'
    'CMAKE -E tar cJf ..\CM.TXZ SRC >& AUX' 'CD ..' 'MD CM' 'CD CM' 'CMAKE -E tar xf ..\CM.TXZ >& AUX'
    'CMAKE -E compare_files SRC\DATA.BIN ..\ARCTEST.DIR\SRC\DATA.BIN && ECHO CMake extracts the same > AUX'
    'CMAKE -E tar xf ..\CM.7Z >& AUX'
    'CMAKE -E compare_files SRC\DATA.BIN ..\ARCTEST.DIR\SRC\DATA.BIN && ECHO and from 7z > AUX'
    'CD ..\B' 'CPACK >& AUX' 'DIR /B bz-* > AUX' 'CD ..')
want libbz2 && debug=(
    'ECHO LIB-DEBUG > AUX' 'PKG REPO ADD /DEBUG LIBS C:\DBGPKG >& AUX' 'PKG INSTALL /DEBUG LIBBZ2 /Y >& AUX'
    'CLANG -g -o BZG.EXE BZ2TEST.C -LC:\DEV\LIB\DEBUG -lbz2 >& AUX' 'DEBUG BZG.EXE < BZG.DBS > AUX' 'ECHO. > AUX'
    'ECHO LIB-NEEDED > AUX' 'PKG REMOVE SDK /Y >& AUX'
    'PKG REMOVE LIBBZ2 /Y >& AUX' 'IF EXIST C:\DEV\LIB\LIBBZ2.A ECHO minizip-ng keeps it > AUX'
    'ECHO LIB-REMOVE > AUX' 'PKG REMOVE MINIZIP LIBARCHIVE LIBBZ2 /Y >& AUX'
    'IF NOT EXIST C:\DEV\INCLUDE\BZLIB.H IF NOT EXIST C:\DEV\LIB\LIBBZ2.A ECHO its files are gone > AUX'
    'IF NOT EXIST C:\DEV\LIB\DEBUG\LIBBZ2.A ECHO its debug package is gone > AUX'
    'PKG VERIFY SDK > AUX' 'CLANG -o HELLO.EXE C:\DEV\SAMPLES\HELLO\HELLO.C >& AUX' 'HELLO > AUX'
    'CLANG -o BZ.EXE BZ2TEST.C -lbz2 >& AUX' 'IF NOT EXIST BZ.EXE ECHO no library, no program > AUX'
    'ECHO LIB-INSTALL > AUX' 'PKG INSTALL LIBBZ2 /Y >& AUX'
    'CLANG -o BZ.EXE BZ2TEST.C -lbz2 >& AUX' 'BZ > AUX')

if want libbz2 || want libsqlite; then
    without=('ECHO LIB-SETUP-WITHOUT > AUX' 'SETUP /DISK:3 /NOBOOT /WITHOUT:SDK /Y >& AUX')
fi

printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'CALL C:\DEV\DEVVARS' 'MD C:\BZ' 'CD C:\BZ' \
    'ECHO LIB-HOST > AUX' "${host[@]}" "${list[@]}" "${verify[@]}" \
    'ECHO LIB-CLANG > AUX' "${clang[@]}" \
    'ECHO LIB-CMAKE > AUX' 'CMAKE -G Ninja -B B >& AUX' 'NINJA -C B >& AUX' "${built[@]}" \
    'ECHO LIB-TAR > AUX' "${tar[@]}" "${debug[@]}" \
    'ECHO LIB-SETUP-WITH > AUX' 'SETUP /DISK:2 /NOBOOT /Y >& AUX' "${without[@]}" \
    'ECHO LIB-END > AUX' 'REBOOT /P' >"$state/$name-autoexec.bat"
printf '%s\r\n' '.BP BZ2_bzopen' 'G' '.K' 'Q' >"$state/$name-debug.txt"
mmd -i "$boot@@1M" ::/BZ 2>/dev/null
mcopy -o -i "$boot@@1M" "$state/$name-autoexec.bat" ::/AUTOEXEC.BAT
# A zone with summer time, which the dates of archives must not depend on.
printf 'TZ=Europe/Madrid\r\n' >"$state/$name-config.sys"
want physfs && printf 'IFS=C:\\DOS64\\CDFS.IFS\r\n' >>"$state/$name-config.sys"
want fluidsynth || want sdl2 || want sdl3 || want sdl2_mixer || want sdl3_mixer && printf 'DEVICE=C:\\DOS64\\HDA.SYS\r\n' >>"$state/$name-config.sys"
want sdl2_net || want sdl3_net || want libcurl || want libssh2 && printf 'DEVICE=C:\\DOS64\\VIRTIO.SYS\r\n' >>"$state/$name-config.sys"
mcopy -o -i "$boot@@1M" "$state/$name-config.sys" ::/CONFIG.SYS
mcopy -o -i "$boot@@1M" "$state/$name-cmake.txt" ::/BZ/CMakeLists.txt
mcopy -o -i "$boot@@1M" "$root/tests/sdk/bz2test/bz2test.c" ::/BZ/bz2test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/zngtest/zngtest.c" ::/BZ/zngtest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/mztest/mztest.c" ::/BZ/mztest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/lzmatest/lzmatest.c" ::/BZ/lzmatest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/lz4test/lz4test.c" ::/BZ/lz4test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/lzotest/lzotest.c" ::/BZ/lzotest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/brtest/brtest.c" ::/BZ/brtest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/fttest/fttest.c" ::/BZ/fttest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/hbtest/hbtest.c" ::/BZ/hbtest.c
mcopy -o -i "$boot@@1M" "$root/third_party/fonts/Arimo-Regular.ttf" ::/BZ/ARIMO.TTF
mcopy -o -i "$boot@@1M" "$root/tests/sdk/oggtest/oggtest.c" ::/BZ/oggtest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/vorbistest/vorbistest.c" ::/BZ/vorbistest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/flactest/flactest.cpp" ::/BZ/flactest.cpp
mcopy -o -i "$boot@@1M" "$root/tests/sdk/optest/optest.c" ::/BZ/optest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/xmptest/xmptest.c" ::/BZ/xmptest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/spxtest/spxtest.c" ::/BZ/spxtest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/mt32test/mt32test.c" ::/BZ/mt32test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/fluidsynthtest/fluidsynthtest.c" ::/BZ/fluidsynthtest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl2test/sdl2test.c" ::/BZ/sdl2test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl2nettest/sdl2nettest.c" ::/BZ/sdl2nettest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl3nettest/sdl3nettest.c" ::/BZ/sdl3nettest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/physfstest/physfstest.c" ::/BZ/physfstest.c
# The archives PhysicsFS mounts, and a disc for the CD drive it finds.
cd_drive=()

if want physfs; then
    rm -rf "$state/$name-physfs"
    mkdir -p "$state/$name-physfs/files/sub"
    printf 'Hello from an archive\n' >"$state/$name-physfs/files/HELLO.TXT"

    for ((byte = 0; byte < 256; byte++)); do
        # shellcheck disable=SC2059
        printf "\\$(printf '%03o' "$byte")"
    done >"$state/$name-physfs/files/sub/numbers.bin"

    (cd "$state/$name-physfs/files" && cmake -E tar cf ../T.ZIP --format=zip HELLO.TXT sub &&
        cmake -E tar cf ../T.7Z --format=7zip HELLO.TXT sub) || exit 1
    mcopy -o -i "$boot@@1M" "$state/$name-physfs/T.ZIP" "$state/$name-physfs/T.7Z" ::/BZ
    xorriso -as mkisofs -quiet -V PHYSFS -o "$state/$name-cd.iso" "$state/$name-physfs/files" || exit 1
    rm -rf "$state/$name-physfs"
    cd_drive=(-drive "if=none,id=cd,media=cdrom,format=raw,file=$state/$name-cd.iso" -device ide-cd,drive=cd,bus=ahci.3)
fi

mcopy -o -i "$boot@@1M" "$root/tests/sdk/tinygltest/tinygltest.c" ::/BZ/tinygltest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/box2dtest/box2dtest.c" ::/BZ/box2dtest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/nghttp2test/nghttp2test.c" ::/BZ/nghttp2.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/nghttp2test/nghttp2test.c" ::/BZ/nghttp2test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/curltest/curltest.c" ::/BZ/curltest.c
want libcurl && mcopy -o -i "$boot@@1M" "$state/$name-certs/testca.pem" ::/BZ/CA.PEM
want libcurl && mcopy -o -i "$boot@@1M" "$state/$name-certs/big.bin" ::/BZ/BIG.REF
mcopy -o -i "$boot@@1M" "$root/tests/sdk/chipmunktest/chipmunktest.c" ::/BZ/chipmunktest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/ssh2test/ssh2test.c" ::/BZ/ssh2test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/gtesttest/gtesttest.cpp" ::/BZ/gtesttest.cpp
mcopy -o -i "$boot@@1M" "$root/tests/sdk/unitytest/unitytest.c" ::/BZ/unitytest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/unitytest/unityfixture.c" ::/BZ/unityfixture.c
want libssh2 && mcopy -o -i "$boot@@1M" "$state/$name-sshd/plain" ::/BZ/PLAIN.KEY
want libssh2 && mcopy -o -i "$boot@@1M" "$state/$name-sshd/plain.pub" ::/BZ/PLAIN.PUB
want libssh2 && mcopy -o -i "$boot@@1M" "$state/$name-sshd/locked" ::/BZ/LOCKED.KEY
want libssh2 && mcopy -o -i "$boot@@1M" "$state/$name-sshd/wide" ::/BZ/WIDE.KEY
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl3test/sdl3test.c" ::/BZ/sdl3test.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl2imagetest/sdl2imagetest.c" ::/BZ/sdl2imagetest.c
if want sdl2_image; then
    mmd -i "$boot@@1M" ::/BZ/IMG
    mcopy -o -Q -i "$boot@@1M" "$root"/third_party/sdl2_image/test/{sample,palette,svg}* ::/BZ/IMG || exit 1
fi
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl3imagetest/sdl3imagetest.c" ::/BZ/sdl3imagetest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl2mixertest/sdl2mixertest.c" ::/BZ/sdl2mixertest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl3mixertest/sdl3mixertest.c" ::/BZ/sdl3mixertest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl2ttftest/sdl2ttftest.c" ::/BZ/sdl2ttftest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sdl3ttftest/sdl3ttftest.c" ::/BZ/sdl3ttftest.c
# A second of a 400 Hz tone, in each format of the host's ffmpeg that SDL_mixer reads, and a module.
if want sdl2_mixer || want sdl3_mixer; then
    mmd -i "$boot@@1M" ::/BZ/MIX
    rm -rf "$state/$name-mix"
    mkdir "$state/$name-mix"

    for tone in "WAV -f wav" "AIF -f aiff" "VOC -f voc" "OGG -c:a vorbis -strict experimental -f ogg" \
        "OPU -c:a libopus -f opus" "FLA -c:a flac -f flac" "MP3 -c:a libmp3lame -f mp3"; do
        read -r extension options <<<"$tone"
        # shellcheck disable=SC2086
        ffmpeg -v error -y -f lavfi -i sine=frequency=400:sample_rate=48000:duration=1 -ac 2 $options \
            "$state/$name-mix/TONE.$extension" || exit 1
    done

    mcopy -o -Q -i "$boot@@1M" "$state/$name-mix"/* ::/BZ/MIX || exit 1
    mcopy -o -i "$boot@@1M" "$root/third_party/libxmp/test/test.xm" ::/BZ/MIX/TEST.XM
    rm -rf "$state/$name-mix"
fi
if want sdl3_image; then
    mmd -i "$boot@@1M" ::/BZ/IMG3
    mcopy -o -Q -i "$boot@@1M" "$root"/third_party/sdl3_image/test/{sample,palette,svg,grey,rgbrgb}* ::/BZ/IMG3 || exit 1
fi
mcopy -o -i "$boot@@1M" "$root/third_party/fluidsynth/sf2/VintageDreamsWaves-v2.sf2" ::/BZ/T.SF2
printf 'echo from-the-command-file\r\n' >"$state/$name-fs.cfg"
printf 'echo typed-at-the-shell\r\nfonts\r\nquit\r\n' >"$state/$name-fs.in"
mcopy -o -i "$boot@@1M" "$state/$name-fs.cfg" ::/BZ/FS.CFG
mcopy -o -i "$boot@@1M" "$state/$name-fs.in" ::/BZ/FS.IN
mcopy -o -i "$boot@@1M" "$root/third_party/libxmp/test/test.xm" ::/BZ/T.XM
mcopy -o -i "$boot@@1M" "$root/third_party/libxmp/test/test.itz" ::/BZ/T.ITZ
mcopy -o -i "$boot@@1M" "$root/third_party/libxmp/test-dev/data/lowtheme.fuchs" ::/BZ/T.FCH
mcopy -o -i "$boot@@1M" "$root/tests/sdk/drtest/drtest.c" "$root/tests/sdk/drtest/tones.h" ::/BZ
mcopy -o -i "$boot@@1M" "$root/tests/sdk/arctest/arctest.c" ::/BZ/arctest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/pcretest/pcretest.c" ::/BZ/pcretest.c
printf 'alpha\r\nbeta\r\n' >"$state/$name-pg-a.txt"
printf 'beta two\n' >"$state/$name-pg-b.txt"
printf 'gamma\r\n' >"$state/$name-pg-c.txt"
mmd -D s -i "$boot@@1M" ::/BZ/PG ::/BZ/PG/SUB
mcopy -o -i "$boot@@1M" "$state/$name-pg-a.txt" ::/BZ/PG/A.TXT
mcopy -o -i "$boot@@1M" "$state/$name-pg-c.txt" ::/BZ/PG/C.TXT
mcopy -o -i "$boot@@1M" "$state/$name-pg-b.txt" ::/BZ/PG/SUB/B.TXT
mcopy -o -i "$boot@@1M" "$root/third_party/pcre2/testdata/testinput1" ::/BZ/PCRE1.IN
mcopy -o -i "$boot@@1M" "$root/third_party/pcre2/testdata/testoutput1" ::/BZ/PCRE1.EXP
mcopy -o -i "$boot@@1M" "$root/tests/sdk/exptest/exptest.c" ::/BZ/exptest.c
# What XMLWF reads: a document with an external entity, another one, one that is not well-formed, and the canonical form
# of the first.
printf '<!DOCTYPE a [<!ENTITY e SYSTEM "E.ENT">]>\n<a z="2" b="1">&e;</a>\n' >"$state/$name-g1.xml"
printf '<b>text</b>' >"$state/$name-e.ent"
printf '<c/>\n' >"$state/$name-g2.xml"
printf '<a><b></a>\n' >"$state/$name-bad.xml"
printf '<a b="1" z="2"><b>text</b></a>' >"$state/$name-g1.canon"
for file in g1.xml:G1.XML g2.xml:G2.XML e.ent:E.ENT bad.xml:BAD.XML g1.canon:G1.CAN; do
    mcopy -o -i "$boot@@1M" "$state/$name-${file%:*}" "::/BZ/${file#*:}"
done
mcopy -o -i "$boot@@1M" "$root/tests/sdk/cjsontest/cjsontest.c" ::/BZ/cjsontest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/initest/initest.c" ::/BZ/initest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/initest/inirtest.cpp" ::/BZ/inirtest.cpp
mcopy -o -i "$boot@@1M" "$root/tests/sdk/cursestest/cursestest.c" ::/BZ/cursestest.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/pngcheck/pngcheck.c" ::/BZ/pngcheck.c
# A PNG with an iTXt chunk, and the same one with that chunk's length three bytes short.
python3 -I - "$state/$name-itxt.png" "$state/$name-itxt.bad" <<'END'
import struct, sys, zlib
def chunk(kind, data, short=0):
    return struct.pack('>I', len(data) - short) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
for path, short in zip(sys.argv[1:], (0, 3)):
    with open(path, 'wb') as png:
        png.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 1, 1, 8, 0, 0, 0, 0)) +
                  chunk(b'iTXt', b'Comment\0\0\0en\0\0mended\r\n\x1a', short) +
                  chunk(b'IDAT', zlib.compress(b'\0\x80')) + chunk(b'IEND', b''))
END
mcopy -o -i "$boot@@1M" "$state/$name-itxt.png" ::/BZ/ITXT.PNG
mcopy -o -i "$boot@@1M" "$state/$name-itxt.bad" ::/BZ/ITXT.BAD
mcopy -o -i "$boot@@1M" "$root/tests/sdk/gifcheck/gifcheck.c" ::/BZ/gifcheck.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/webpcheck/webpcheck.c" ::/BZ/webpcheck.c
# What libwebp's tools read: two frames as PNG, the first one's pixels as PPM, a JPEG and an animated GIF.
python3 -I - "$state/$name-f1.png" "$state/$name-f2.png" "$state/$name-f1.ppm" <<'END'
import struct, sys, zlib
def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
for number, path in enumerate(sys.argv[1:3]):
    rows = [bytes(v & 0xff for x in range(32) for v in (x * 8, y * 10, number * 200)) for y in range(24)]
    with open(path, 'wb') as png:
        png.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 32, 24, 8, 2, 0, 0, 0)) +
                  chunk(b'IDAT', zlib.compress(b''.join(b'\0' + row for row in rows))) + chunk(b'IEND', b''))
    if number == 0:
        with open(sys.argv[3], 'wb') as ppm:
            ppm.write(b'P6\n32 24\n255\n' + b''.join(rows))
END
mmd -D s -i "$boot@@1M" ::/WT
mcopy -o -i "$boot@@1M" "$state/$name-f1.png" ::/WT/F1.PNG
mcopy -o -i "$boot@@1M" "$state/$name-f2.png" ::/WT/F2.PNG
mcopy -o -i "$boot@@1M" "$state/$name-f1.ppm" ::/WT/F1.PPM
mcopy -o -i "$boot@@1M" "$root/third_party/libjpeg-turbo/testimages/testorig.jpg" ::/WT/J.JPG
mcopy -o -i "$boot@@1M" "$root/third_party/giflib/pic/fire.gif" ::/WT/G.GIF
mcopy -o -i "$boot@@1M" "$root/tests/sdk/dav1dcheck/dav1dcheck.c" ::/BZ/dav1dcheck.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/aomcheck/aomcheck.c" ::/BZ/aomcheck.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/kvzcheck/kvzcheck.c" ::/BZ/kvzcheck.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/avifcheck/avifcheck.c" ::/BZ/avifcheck.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/de265check/de265check.cpp" ::/BZ/de265check.cpp
mcopy -o -i "$boot@@1M" "$root/tests/sdk/heifcheck/heifcheck.cpp" ::/BZ/heifcheck.cpp
mcopy -o -i "$boot@@1M" "$root/tests/sdk/jpegcheck/jpegcheck.c" ::/BZ/jpegcheck.c
mcopy -o -i "$boot@@1M" "$root/tests/sdk/xml2test/xml2test.c" ::/BZ/xml2test.c
printf '<a z="2" b="1"><b>one</b><b>two</b></a>\n' >"$state/$name-x1.xml"
printf '<a b="1" z="2"><b>one</b><b>two</b></a>' >"$state/$name-x1.canon"
mcopy -o -i "$boot@@1M" "$state/$name-x1.xml" ::/BZ/X1.XML
mcopy -o -i "$boot@@1M" "$state/$name-x1.canon" ::/BZ/X1.CAN
mcopy -o -i "$boot@@1M" "$root/tests/sdk/sqlitetest/sqlitetest.c" ::/BZ/sqlitetest.c
mcopy -o -i "$boot@@1M" "$state/$name-shell.sql" ::/BZ/SH.SQL
mcopy -o -i "$boot@@1M" "$state/$name-debug.txt" ::/BZ/BZG.DBS
rm -f "$log"

# FluidSynth's audio driver needs a sound card; what it plays is thrown away.
sound=()
want fluidsynth || want sdl2 || want sdl3 || want sdl2_mixer || want sdl3_mixer && sound=(-audiodev none,id=snd -device intel-hda -device hda-duplex,audiodev=snd)

# shellcheck disable=SC2086
timeout "${TIMEOUT:-7200}" "$qemu" -name "dos64-$name" -machine q35 $accel -m 2048 -display none \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
    -drive "if=pflash,format=raw,file=$vars" -serial "file:$log" -device ahci,id=ahci "${sound[@]}" "${nic[@]}" "${cd_drive[@]}" \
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

[ "$full" -eq 1 ] && check "the SDK's own zlib and Zstandard" LIB-HOST LIB-LIST '^ztest: ok'
want libbz2 && check "a program built on the host" LIB-HOST LIB-LIST '^bz2test: ok'
want libbz2 && check "BZIP2RECOVER.EXE saves a file's blocks" LIB-HOST LIB-LIST '^bzip2recover saves the block'
want zlib-ng && check "and zlib-ng's" LIB-HOST LIB-LIST '^zngtest: ok'
want zlib-ng && check "MINIGZIP.EXE works on redirected data" LIB-HOST LIB-LIST '^minigzip reads and writes redirected'
want zlib-ng && check "and MINIDEFLATE.EXE" LIB-HOST LIB-LIST '^and minideflate does so too'
want liblzma && check "and liblzma's" LIB-HOST LIB-LIST '^lzmatest: ok'
want liblzma && check "XZ.EXE and XZDEC.EXE" LIB-HOST LIB-LIST '^xz keeps its input and xzdec expands it'
want liblzma && check "XZ on redirected data, XZCAT too" LIB-HOST LIB-LIST '^xz reads and writes redirected data'
want liblzma && check "XZ replaces its input" LIB-HOST LIB-LIST '^xz replaces its input'
want liblzma && check "and UNXZ brings it back" LIB-HOST LIB-LIST '^unxz brings it back'
want liblzma && check "LZMA and LZMADEC.EXE" LIB-HOST LIB-LIST '^lzmadec expands what lzma wrote'
want liblzma && check "LZMAINFO.EXE" LIB-HOST LIB-LIST 'Uncompressed size:'
want liblzma && check "XZ lists files its wildcards name" LIB-HOST LIB-LIST '^ *[0-9]+ +[0-9]+ .*totals|Y\.xz'
want liblz4 && check "and liblz4's" LIB-HOST LIB-LIST '^lz4test: ok'
want liblz4 && check "UNLZ4.EXE expands what LZ4.EXE wrote" LIB-HOST LIB-LIST '^unlz4 expands what lz4 wrote'
want liblz4 && check "LZ4 on redirected data, LZ4CAT too" LIB-HOST LIB-LIST '^lz4 reads and writes redirected data'
want liblz4 && check "LZ4 takes a directory" LIB-HOST LIB-LIST '^lz4 takes a directory'
want liblz4 && check "and wildcards" LIB-HOST LIB-LIST '^lz4 takes wildcards'
want liblzo && check "and liblzo2's" LIB-HOST LIB-LIST '^lzotest: ok'
want brotli && check "and Brotli's" LIB-HOST LIB-LIST '^brtest: ok'
want brotli && check "BROTLI.EXE takes wildcards" LIB-HOST LIB-LIST '^brotli takes wildcards'
want brotli && check "and redirected data" LIB-HOST LIB-LIST '^brotli reads and writes redirected data'
want libarchive && check "and libarchive's" LIB-HOST LIB-LIST '^arctest: ok'
want libarchive && check "BSDTAR.EXE extracts what it archived" LIB-HOST LIB-LIST '^bsdtar extracts what it archived'
want libarchive && check "and -C leaves the current directory" LIB-HOST LIB-LIST '^bsdtar leaves the current directory'
want libarchive && check "appends a file" TAR-APPENDED TAR-PIPED '^AT/SUB/B\.BIN'
want libarchive && check "writes one to redirected output" TAR-APPENDED TAR-PIPED '^bsdtar writes a file to redirected'
want libarchive && check "and reads a piped archive" TAR-PIPED CAT-EXPANDED '^AT/SUB/B\.BIN'
want libarchive && check "BSDCAT.EXE expands one" CAT-EXPANDED CPIO-LIST '^AT/A\.BIN'
want libarchive && check "BSDCPIO.EXE lists names with '/'" LIB-HOST LIB-LIST '1086464 .* AT/SUB/B\.BIN'
want libarchive && check "extracts them" LIB-HOST LIB-LIST '^bsdcpio extracts what it archived'
want libarchive && check "and copies a list of files" LIB-HOST LIB-LIST '^bsdcpio copies a list of files'
want libarchive && check "BSDUNZIP.EXE takes a password" LIB-HOST LIB-LIST '^bsdunzip extracts an encrypted ZIP'
want libarchive && check "and BSDTAR.EXE asks for one" LIB-HOST LIB-LIST '^bsdtar asks for a password'
want pcre2 && check "and PCRE2's" LIB-HOST LIB-LIST '^pcretest: ok'
want pcre2 && check "PCRE2GREP.EXE searches a directory" LIB-HOST LIB-LIST '^PG\\A\.TXT:alpha'
want pcre2 && check "counts the matches of a wildcard's files" LIB-HOST LIB-LIST '^PG\\A\.TXT:1'
want pcre2 && check "searches the files it is told to include" LIB-HOST LIB-LIST '^PG\\SUB\\B\.TXT:beta two'
want pcre2 && check "and redirected input" LIB-HOST LIB-LIST '^alpha'
want pcre2 && check "PCRE2TEST.EXE passes PCRE2's first test" LIB-HOST LIB-LIST '^pcre2test gives its first test results'
want pcre2 && check "PCRE2's own of its compiler" LIB-HOST LIB-LIST '^All JIT regression tests are successfully passed'
want pcre2 && check "with wrong UTF-8" \
    LIB-HOST LIB-LIST '^All invalid UTF8 JIT regression tests are successfully passed'
want pcre2 && check "and wrong UTF-32" \
    LIB-HOST LIB-LIST '^All invalid UTF32 JIT regression tests are successfully passed'
want expat && check "and Expat's" LIB-HOST LIB-LIST '^exptest: ok'
want expat && check "XMLWF.EXE writes the canonical form" LIB-HOST LIB-LIST '^xmlwf writes the canonical form'
want expat && check "and refuses what is not well-formed" LIB-HOST LIB-LIST '^STDIN:1:[0-9]+: mismatched tag'
want expat && check "whose salt is DOS64's random numbers" LIB-HOST LIB-LIST '^expat: Entropy: RANDOM\$'
want expat && check "Expat's own tests" LIB-HOST LIB-LIST '^100%: Checks: [0-9]+, Failed: 0'
want cjson && check "and cJSON's" LIB-HOST LIB-LIST '^cjsontest: ok'

if want cjson; then
    for test in "${cjson_suite[@]}"; do
        check "cJSON's own $test" LIB-HOST LIB-LIST "^cjson $test passed"
    done
fi

want inih && check "and inih's" LIB-HOST LIB-LIST '^initest: ok'
want inih && check "and INIReader's" LIB-HOST LIB-LIST '^inirtest: ok'

if want inih; then
    for test in "${inih_tests[@]}" "${inih_examples[@]%:*}"; do
        check "inih's own $test" LIB-HOST LIB-LIST "^inih $test passed"
    done
fi

want pdcurses && check "and PDCurses'" LIB-HOST LIB-LIST '^cursestest: ok'
want libpng && check "and libpng's" LIB-HOST LIB-LIST '^pngcheck: ok'
want libpng && check "PNGFIX.EXE reads a wildcard's file" LIB-HOST LIB-LIST '^IDAT OK .*pngtest\.png'
want libpng && check "and keeps what is good" LIB-HOST LIB-LIST '^pngfix keeps a good image'
want libpng && check "PNG-FIX-ITXT.EXE mends an iTXt chunk" LIB-HOST LIB-LIST '^png-fix-itxt mends a length'

if want libpng; then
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
fi

want giflib && check "and giflib's" LIB-HOST LIB-LIST '^gifcheck: ok'

if want giflib; then
    check "giflib's own tests run" LIB-HOST LIB-LIST '^gif tests run'
    rm -rf "$state/$name-gif"
    mkdir "$state/$name-gif"
    mcopy -n -Q -i "$boot@@1M" '::/GIF/R/*' "$state/$name-gif" 2>/dev/null
    expect_gif() {
        python3 -I "$root/tests/lemu/sdk-libraries/gif-tests.py" check "$root/third_party/giflib" "$state/$name-gif"
    }

    if expect_gif; then
        echo "ok   and write what they should"
    else
        echo "FAIL and write what they should"
        failures=$((failures + 1))
    fi

    rm -rf "$state/$name-gif"
fi

want libwebp && check "and libwebp's" LIB-HOST LIB-LIST '^webpcheck: ok'
want libwebp && check "CWEBP.EXE and DWEBP.EXE work on redirected data" LIB-HOST LIB-LIST '^cwebp and dwebp keep every pixel'
want libwebp && check "WEBPINFO.EXE reads a JPEG's image" LIB-HOST LIB-LIST '^ *Width: *227'
want libwebp && check "IMG2WEBP.EXE takes frames named with a wildcard" LIB-HOST LIB-LIST '^Number of frames: 2 *.?$'
want libwebp && check "and GIF2WEBP.EXE an animated GIF" LIB-HOST LIB-LIST '^Features present: animation'

if want libwebp; then
    check "libwebp's tests of decoding run" LIB-HOST LIB-LIST '^webp tests run'
    rm -rf "$state/$name-webp"
    mkdir "$state/$name-webp"
    mcopy -n -Q -i "$boot@@1M" '::/WEBP/R/*' "$state/$name-webp" 2>/dev/null

    if python3 -I "$root/tests/lemu/sdk-libraries/webp-tests.py" check "$root/third_party/libwebp-test-data" \
        "$state/$name-webp"; then
        echo "ok   and write what they write everywhere"
    else
        echo "FAIL and write what they write everywhere"
        failures=$((failures + 1))
    fi

    rm -rf "$state/$name-webp"
fi

same_planes() # <library> <file> <MD5 sum>
{
    if mcopy -n -Q -i "$boot@@1M" "::/HEIF/$2" "$state/$name-$2" 2>/dev/null &&
        [ "$(md5sum "$state/$name-$2" | cut -d' ' -f1)" = "$3" ]; then
        echo "ok   $1's planes are those it decodes elsewhere"
    else
        echo "FAIL $1's planes are those it decodes elsewhere"
        failures=$((failures + 1))
    fi

    rm -f "$state/$name-$2"
}

same_md5() # <what> <file of \AV1> <MD5 sum>
{
    expect "$1" [ "$(mtype -i "$boot@@1M" "::/AV1/$2" 2>/dev/null | tr -d '\r\n' | cut -c1-32)" = "$3" ]
}

want libdav1d && check "and dav1d's" LIB-HOST LIB-LIST '^dav1dcheck: ok'
want libaom && check "and libaom's" LIB-HOST LIB-LIST '^aomcheck: ok'
want libavif && check "and libavif's" LIB-HOST LIB-LIST '^avifcheck: ok'
want libkvazaar && check "and kvazaar's" LIB-HOST LIB-LIST '^kvzcheck: ok'
want libde265 && check "and libde265's" LIB-HOST LIB-LIST '^de265check: ok'
want libde265 && same_planes libde265 DE265.YUV b81538fa33a67278e5263e231e43ca98
want libde265 && check "DEC265.EXE works on redirected data" LIB-HOST LIB-LIST '^dec265 decodes redirected data'
want libde265 && same_planes DEC265.EXE DEC265.YUV b81538fa33a67278e5263e231e43ca98
want libheif && check "and libheif's" LIB-HOST LIB-LIST '^heifcheck: ok'
want libheif && check "HEIF-INFO.EXE describes a HEIC" LIB-HOST LIB-LIST '^compatible brands: mif1, heic'
want libheif && check "HEIF-CONVERT.EXE writes its pictures" LIB-HOST LIB-LIST '^Written to EX-2\.png'
want libheif && check "HEIF-ENC.EXE encodes AVIF" LIB-HOST LIB-LIST '^MIME type: image/avif'
want libheif && check "HEIF-THUMBNAILER.EXE shrinks one, and HEIF-ENC.EXE encodes it" LIB-HOST LIB-LIST '^image: 64x42 '
want libheif && check "and takes images named with a wildcard" LIB-HOST LIB-LIST '^File contains 2 images'
want libheif && same_planes libheif HEIF.YUV 72004b2e38cdc1cd82548d4fd2d6d1f3
# Catch2's summary, which says how many failed, if any did.
passed='^(All tests passed|test cases:([^f]|f[^a])*$)'
want libheif && check "libheif's own tests" LIB-HOST 'heif tests two' "$passed"
want libheif && check "and those of its second program" 'heif tests two' LIB-LIST "$passed"
want libjpeg && check "and libjpeg-turbo's" LIB-HOST LIB-LIST '^jpegcheck: ok'
if want libjpeg; then
    check "libjpeg-turbo's own tests of its tools run" LIB-HOST LIB-LIST '^jpeg tests run'
    check "DJPEG.EXE writes a redirected image" LIB-HOST LIB-LIST '^djpeg writes a redirected image'
    check "CJPEG.EXE reads and writes them" LIB-HOST LIB-LIST '^cjpeg reads and writes redirected images'
    check "and JPEGTRAN.EXE" LIB-HOST LIB-LIST '^jpegtran does so too'
    check "WRJPGCOM.EXE and RDJPGCOM.EXE" LIB-HOST LIB-LIST '^rewritten'
    check "TJBENCH.EXE runs" LIB-HOST LIB-LIST '^tjbench runs'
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
fi

want libsqlite && check "and SQLite's" LIB-HOST LIB-LIST '^sqlitetest: ok'
want libsqlite && check "SQLite's speedtest1, verifying" LIB-HOST LIB-LIST '^speedtest1 passed'
want libsqlite && check "its shell asks a database" LIB-HOST LIB-LIST '^shell\|3\|one,two'
want libsqlite && check "writes a file, and its directories" LIB-HOST LIB-LIST '^wrote\|5'
want libsqlite && check "reads it back" LIB-HOST LIB-LIST '^read\|DOS64'
want libsqlite && check "lists a directory tree" LIB-HOST LIB-LIST '^found\|3'
want libsqlite && check "with modes" LIB-HOST LIB-LIST '^mode\|-rw-rw-rw-'
want libsqlite && check "gives a file a time, and reads it" LIB-HOST LIB-LIST '^stamp\|1000000000'
want libsqlite && check "times a query" LIB-HOST LIB-LIST '^Run Time: real [0-9.]+'
want libsqlite && check "and changes directory" LIB-HOST LIB-LIST '^here\|5'
want libsqlite && check "its command line takes SQL" LIB-HOST LIB-LIST '^42'
want libxml2 && check "and libxml2's" LIB-HOST LIB-LIST '^xml2test: ok'
want libxml2 && check "XMLLINT.EXE evaluates XPath on a wildcard's file" LIB-HOST LIB-LIST '^3$'
want libxml2 && check "writes canonical XML from redirected input" LIB-HOST LIB-LIST '^xmllint writes canonical XML'
want libxml2 && check "and reformats" LIB-HOST LIB-LIST '^  <b>two</b>'
want libxml2 && check "XMLCATALOG.EXE finds what it added" LIB-HOST LIB-LIST '^file:///C:/BZ/X1.XML'
want libxml2 && check "libxml2's own regression tests" LIB-HOST LIB-LIST '^Total [0-9]{4} tests, no errors'

if want libxml2; then
    for test in pars cat api char dict; do
        check "and its $test ones" LIB-HOST LIB-LIST "^xml2$test passed"
    done
fi

want freetype && check "and FreeType's" LIB-HOST LIB-LIST '^fttest: ok'
want harfbuzz && check "and HarfBuzz's" LIB-HOST LIB-LIST '^hbtest: ok'
want libogg && check "and libogg's" LIB-HOST LIB-LIST '^oggtest: ok'
want libvorbis && check "and libvorbis's" LIB-HOST LIB-LIST '^vorbistest: ok'
want libflac && check "and libFLAC's" LIB-HOST LIB-LIST '^flactest: ok'
want libflac && check "FLAC.EXE encodes on threads and tests" LIB-HOST LIB-LIST '^flac tests what its wildcards name'
want libflac && check "and brings the sound back, redirected" LIB-HOST LIB-LIST '^flac brings the sound back'
want libflac && check "and METAFLAC.EXE tags it" LIB-HOST LIB-LIST '^ARTIST=DOS64'
want opusfile && check "and opusfile's" LIB-HOST LIB-LIST '^optest: ok'
want dr_libs && check "and dr_libs'" LIB-HOST LIB-LIST '^drtest: ok'
want libxmp && check "and libxmp's" LIB-HOST LIB-LIST '^xmptest: ok'
want libxmp && check "libxmp unpacks a ProWizard module" LIB-HOST LIB-LIST '^xmptest: T.FCH: 4 channels, .*Fuchs'
want physfs && check "and PhysicsFS's" LIB-HOST LIB-LIST '^physfstest: ok'
want physfs && check "which reads a ZIP" LIB-HOST LIB-LIST '^physfstest: read T\.ZIP'
want physfs && check "and a 7z archive" LIB-HOST LIB-LIST '^physfstest: read T\.7Z'
want physfs && check "and finds the CD drive" LIB-HOST LIB-LIST '^physfstest: CD in [C-Z]:'
want physfs && check "TEST_PHYSFS.EXE runs" LIB-HOST LIB-LIST 'Compiled against PhysicsFS version 3\.2\.0'
want tinygl && check "and TinyGL's" LIB-HOST LIB-LIST '^tinygltest: ok'
want tinygl && check "whose gears example builds from its documentation and runs" LIB-HOST LIB-LIST '^gears drew its frames'
want box2d && check "and Box2D's" LIB-HOST LIB-LIST '^box2dtest: ok'
want box2d && check "Box2D's own unit tests" LIB-HOST LIB-LIST '^All Box2D tests passed!'
want chipmunk2d && check "and Chipmunk2D's" LIB-HOST LIB-LIST '^chipmunktest: ok'
want libnghttp2 && check "and nghttp2's" LIB-HOST LIB-LIST '^nghttp2test: ok'
want libcurl && check "and libcurl's" LIB-HOST LIB-LIST '^curltest: ok'
want libssh2 && check "and libssh2's" LIB-HOST LIB-LIST '^ssh2test: ok'
want googletest && check "and GoogleTest's" LIB-HOST LIB-LIST '^gtesttest: ok'
want unity && check "and Unity's" LIB-HOST LIB-LIST '^unitytest: ok'
want unity && check "and Unity's fixtures" LIB-HOST LIB-LIST '^unityfixture: ok'
want libcurl && check "curl says what it is" LIB-HOST LIB-LIST '^curl 8\.24\.0 .*pc-dos64'
want libcurl && check "with HTTP/2" LIB-HOST LIB-LIST '^Features:.*HTTP2'
want libcurl && check "curl downloads" LIB-HOST LIB-LIST '^curl downloads to a file'
want libcurl && check "and redirects bytes" LIB-HOST LIB-LIST '^curl writes bytes'
want libcurl && check "and -O" LIB-HOST LIB-LIST '^curl names the file'
want libcurl && check "and in parallel" LIB-HOST LIB-LIST '^curl downloads two'
want libcurl && check "and saves cookies to a path" LIB-HOST LIB-LIST 'taken[[:space:]]*yes'
want libcurl && check "and --create-dirs" LIB-HOST LIB-LIST '^curl makes the directories'
want libcurl && check "and sends its input" LIB-HOST LIB-LIST '^curl sends its input'
want libcurl && check "and posts" LIB-HOST LIB-LIST 'posted=by-curl'
want libcurl && check "curl speaks HTTP/2" LIB-HOST LIB-LIST '^HTTP/2 200'
want libcurl && check "and refuses a certificate" LIB-HOST LIB-LIST '^curl refuses with 60'
want libcurl && check "curl over FTP" LIB-HOST LIB-LIST '^curl uploads and downloads'
want libcurl && check "and FTPS" LIB-HOST LIB-LIST '^curl downloads over FTPS'
want libcurl && check "and active mode" LIB-HOST LIB-LIST '^curl downloads in active'
want libcurl && check "curl shows its manual" LIB-HOST LIB-LIST 'ALL OPTIONS'
want libcurl && check "and its exit codes" LIB-HOST LIB-LIST '^curl fails with 7'
want speexdsp && check "and SpeexDSP's" LIB-HOST LIB-LIST '^spxtest: ok'
want fluidsynth && check "and FluidSynth's, played on the sound card" LIB-HOST LIB-LIST '^fluidsynthtest: ok'
want fluidsynth && check "the fluidsynth program renders a MIDI file" LIB-HOST LIB-LIST '^fluidsynthtest: sound'
want fluidsynth && check "and reads a command file" LIB-HOST LIB-LIST 'from-the-command-file'
want fluidsynth && check "and its shell" LIB-HOST LIB-LIST 'typed-at-the-shell'
want libmt32emu && check "and libmt32emu's" LIB-HOST LIB-LIST '^mt32test: ok'
want sdl3 && check "and SDL 3's" LIB-HOST LIB-LIST '^sdl3test: ok'
want sdl3 && check "which plays on the sound card" LIB-HOST LIB-LIST '^sdl3test: played'
want sdl3 && check "and records from it" LIB-HOST LIB-LIST '^sdl3test: recorded'
want sdl3 && check "and reads a gamepad the test stands in for" LIB-HOST LIB-LIST '^sdl3test: gamepad'
want sdl2_image && check "and SDL_image's" LIB-HOST LIB-LIST '^sdl2imagetest: ok'
want sdl2_image && check "SHOWIMAGE.EXE shows a picture and saves it" LIB-HOST LIB-LIST '^sdl2imagetest: same picture'
want sdl2_image && check "SHOWANIM.EXE plays one" LIB-HOST LIB-LIST '^SHOWANIM 0'
want sdl3_image && check "and SDL_image's for SDL 3" LIB-HOST LIB-LIST '^sdl3imagetest: ok'
want sdl3_image && check "SHOWIMAGE3.EXE shows a picture and saves it" LIB-HOST LIB-LIST '^sdl3imagetest: same picture'
want sdl3_image && check "SHOWANIM3.EXE plays one" LIB-HOST LIB-LIST '^SHOWANIM3 0'
want sdl2_mixer && check "and SDL_mixer's" LIB-HOST LIB-LIST '^sdl2mixertest: ok'
want sdl2_mixer && check "which synthesizes MIDI with Timidity" LIB-HOST LIB-LIST '^sdl2mixertest: timidity'
want sdl2_mixer && check "and with FluidSynth" LIB-HOST LIB-LIST '^sdl2mixertest: fluidsynth'
want sdl2_mixer && check "PLAYMUS.EXE plays the music of a wildcard" LIB-HOST LIB-LIST '^PLAYMUS 0'
want sdl3_mixer && check "and SDL_mixer's for SDL 3" LIB-HOST LIB-LIST '^sdl3mixertest: ok'
want sdl3_mixer && check "which synthesizes MIDI with Timidity too" LIB-HOST LIB-LIST '^sdl3mixertest: timidity'
want sdl3_mixer && check "and with FluidSynth too" LIB-HOST LIB-LIST '^sdl3mixertest: fluidsynth'
want sdl2_net && check "and SDL_net's" LIB-HOST LIB-LIST '^sdl2nettest: ok'
want sdl3_net && check "and SDL_net's for SDL 3" LIB-HOST LIB-LIST '^sdl3nettest: ok'
want sdl3_net && check "get-local-addrs shows the card's address" LIB-HOST LIB-LIST '10\.0\.2\.15'
want sdl3_net && check "and resolve-hostnames resolves" LIB-HOST LIB-LIST '10\.0\.2\.2: 10\.0\.2\.2'
want sdl2_ttf && check "and SDL_ttf's" LIB-HOST LIB-LIST '^sdl2ttftest: ok'
want sdl3_ttf && check "and SDL_ttf's for SDL 3" LIB-HOST LIB-LIST '^sdl3ttftest: ok'
want sdl3_ttf && check "SHOWFONT.EXE draws a font's glyphs" LIB-HOST LIB-LIST '^SHOWFONT drew its glyphs'
want sdl2 && check "and SDL 2's" LIB-HOST LIB-LIST '^sdl2test: ok'
want sdl2 && check "which plays on the sound card" LIB-HOST LIB-LIST '^sdl2test: played'
want sdl2 && check "and records from it" LIB-HOST LIB-LIST '^sdl2test: recorded'
want sdl2 && check "and reads a gamepad the test stands in for" LIB-HOST LIB-LIST '^sdl2test: gamepad'
want minizip && check "and minizip-ng's" LIB-HOST LIB-LIST '^mztest: ok'
want minizip && check "MINIZIP.EXE extracts what it archived" LIB-HOST LIB-LIST '^minizip extracts what it archived'
want minizip && check "and with AES a wildcard's files" LIB-HOST LIB-LIST '^and with AES'
want zlib-ng && check "zlib-ng's package is installed" LIB-LIST LIB-CLANG '^ *ZLIB-NG '
want liblzma && check "and liblzma's" LIB-LIST LIB-CLANG '^ *LIBLZMA '
want liblz4 && check "and liblz4's" LIB-LIST LIB-CLANG '^ *LIBLZ4 '
want liblzo && check "and liblzo2's" LIB-LIST LIB-CLANG '^ *LIBLZO '
want brotli && check "and Brotli's" LIB-LIST LIB-CLANG '^ *BROTLI '
want libarchive && check "and libarchive's" LIB-LIST LIB-CLANG '^ *LIBARCHIVE '
want pcre2 && check "and PCRE2's" LIB-LIST LIB-CLANG '^ *PCRE2 '
want expat && check "and Expat's" LIB-LIST LIB-CLANG '^ *EXPAT '
want cjson && check "and cJSON's" LIB-LIST LIB-CLANG '^ *CJSON '
want inih && check "and inih's" LIB-LIST LIB-CLANG '^ *INIH '
want libxml2 && check "and libxml2's" LIB-LIST LIB-CLANG '^ *LIBXML2 '
want pdcurses && check "and PDCurses'" LIB-LIST LIB-CLANG '^ *PDCURSES '
want libpng && check "and libpng's" LIB-LIST LIB-CLANG '^ *LIBPNG '
want giflib && check "and giflib's" LIB-LIST LIB-CLANG '^ *GIFLIB '
want libwebp && check "and libwebp's" LIB-LIST LIB-CLANG '^ *LIBWEBP '
want libdav1d && check "and dav1d's" LIB-LIST LIB-CLANG '^ *LIBDAV1D '
want libaom && check "and libaom's" LIB-LIST LIB-CLANG '^ *LIBAOM '
want libavif && check "and libavif's" LIB-LIST LIB-CLANG '^ *LIBAVIF '
want libkvazaar && check "and kvazaar's" LIB-LIST LIB-CLANG '^ *LIBKVAZAAR '
want libde265 && check "and libde265's" LIB-LIST LIB-CLANG '^ *LIBDE265 '
want libheif && check "and libheif's" LIB-LIST LIB-CLANG '^ *LIBHEIF '
want libjpeg && check "and libjpeg-turbo's" LIB-LIST LIB-CLANG '^ *LIBJPEG '
want libsqlite && check "and SQLite's" LIB-LIST LIB-CLANG '^ *LIBSQLITE '
want libsqlite && check "and SQLite's shell" LIB-LIST LIB-CLANG '^ *SQLITE '
want freetype && check "and FreeType's" LIB-LIST LIB-CLANG '^ *FREETYPE '
want harfbuzz && check "and HarfBuzz's" LIB-LIST LIB-CLANG '^ *HARFBUZZ '
want libogg && check "and libogg's" LIB-LIST LIB-CLANG '^ *LIBOGG '
want libvorbis && check "and libvorbis's" LIB-LIST LIB-CLANG '^ *LIBVORBIS '
want libflac && check "and libFLAC's" LIB-LIST LIB-CLANG '^ *LIBFLAC '
want libopus && check "and libopus's" LIB-LIST LIB-CLANG '^ *LIBOPUS '
want opusfile && check "and opusfile's" LIB-LIST LIB-CLANG '^ *OPUSFILE '
want dr_libs && check "and dr_libs'" LIB-LIST LIB-CLANG '^ *DR_LIBS '
want libxmp && check "and libxmp's" LIB-LIST LIB-CLANG '^ *LIBXMP '
want physfs && check "and PhysicsFS's" LIB-LIST LIB-CLANG '^ *PHYSFS '
want tinygl && check "and TinyGL's" LIB-LIST LIB-CLANG '^ *TINYGL '
want box2d && check "and Box2D's" LIB-LIST LIB-CLANG '^ *BOX2D '
want chipmunk2d && check "and Chipmunk2D's" LIB-LIST LIB-CLANG '^ *CHIPMUNK2D '
want libnghttp2 && check "and nghttp2's" LIB-LIST LIB-CLANG '^ *LIBNGHTTP2 '
want libssh2 && check "and libssh2's" LIB-LIST LIB-CLANG '^ *LIBSSH2 '
want googletest && check "and GoogleTest's" LIB-LIST LIB-CLANG '^ *GOOGLETEST '
want unity && check "and Unity's" LIB-LIST LIB-CLANG '^ *UNITY '
want libcurl && check "and libcurl's" LIB-LIST LIB-CLANG '^ *LIBCURL '
want speexdsp && check "and SpeexDSP's" LIB-LIST LIB-CLANG '^ *SPEEXDSP '
want fluidsynth && check "and FluidSynth's" LIB-LIST LIB-CLANG '^ *FLUIDSYNTH '
want libmt32emu && check "and libmt32emu's" LIB-LIST LIB-CLANG '^ *LIBMT32EMU '
want sdl2 && check "and SDL 2's" LIB-LIST LIB-CLANG '^ *SDL2 '
want sdl3 && check "and SDL 3's" LIB-LIST LIB-CLANG '^ *SDL3 '
want sdl2_image && check "and SDL_image's" LIB-LIST LIB-CLANG '^ *SDL2_IMAGE '
want sdl3_image && check "and SDL_image's for SDL 3" LIB-LIST LIB-CLANG '^ *SDL3_IMAGE '
want sdl2_mixer && check "and SDL_mixer's" LIB-LIST LIB-CLANG '^ *SDL2_MIXER '
want sdl3_mixer && check "and SDL_mixer's for SDL 3" LIB-LIST LIB-CLANG '^ *SDL3_MIXER '
want sdl2_ttf && check "and SDL_ttf's" LIB-LIST LIB-CLANG '^ *SDL2_TTF '
want sdl2_net && check "and SDL_net's" LIB-LIST LIB-CLANG '^ *SDL2_NET '
want sdl3_net && check "and SDL_net's for SDL 3" LIB-LIST LIB-CLANG '^ *SDL3_NET '
want sdl3_ttf && check "and SDL_ttf's for SDL 3" LIB-LIST LIB-CLANG '^ *SDL3_TTF '
want minizip && check "and minizip-ng's" LIB-LIST LIB-CLANG '^ *MINIZIP '
want libbz2 && check "the package is installed" LIB-LIST LIB-CLANG '^ *LIBBZ2 '
want libbz2 && check "the header is the library's" LIB-LIST LIB-CLANG 'BZLIB\.H.*LIBBZ2|LIBBZ2.*BZLIB\.H'
want libbz2 && check "zlib is the SDK's" LIB-LIST LIB-CLANG 'LIBZ\.A.*SDK|SDK.*LIBZ\.A'
want libbz2 && check "clang links it" LIB-CLANG LIB-CMAKE '^bz2test: ok'
want zlib-ng && check "and zlib-ng" LIB-CLANG LIB-CMAKE '^zngtest: ok'
want liblzma && check "and liblzma" LIB-CLANG LIB-CMAKE '^lzmatest: ok'
want liblz4 && check "and liblz4" LIB-CLANG LIB-CMAKE '^lz4test: ok'
want liblzo && check "and liblzo2" LIB-CLANG LIB-CMAKE '^lzotest: ok'
want brotli && check "and Brotli" LIB-CLANG LIB-CMAKE '^brtest: ok'
want libarchive && check "and libarchive" LIB-CLANG LIB-CMAKE '^arctest: ok'
want pcre2 && check "and PCRE2" LIB-CLANG LIB-CMAKE '^pcretest: ok'
want expat && check "and Expat" LIB-CLANG LIB-CMAKE '^exptest: ok'
want cjson && check "and cJSON" LIB-CLANG LIB-CMAKE '^cjsontest: ok'
want inih && check "and inih" LIB-CLANG LIB-CMAKE '^initest: ok'
want inih && check "and INIReader" LIB-CLANG LIB-CMAKE '^inirtest: ok'
want libxml2 && check "and libxml2" LIB-CLANG LIB-CMAKE '^xml2test: ok'
want pdcurses && check "and PDCurses" LIB-CLANG LIB-CMAKE '^cursestest: ok'
want libpng && check "and libpng" LIB-CLANG LIB-CMAKE '^pngcheck: ok'
want giflib && check "and giflib" LIB-CLANG LIB-CMAKE '^gifcheck: ok'
want libwebp && check "and libwebp" LIB-CLANG LIB-CMAKE '^webpcheck: ok'
want libdav1d && check "and dav1d" LIB-CLANG LIB-CMAKE '^dav1dcheck: ok'
want libaom && check "and libaom" LIB-CLANG LIB-CMAKE '^aomcheck: ok'
want libavif && check "and libavif" LIB-CLANG LIB-CMAKE '^avifcheck: ok'
want libkvazaar && check "and kvazaar" LIB-CLANG LIB-CMAKE '^kvzcheck: ok'
want libde265 && check "and libde265" LIB-CLANG LIB-CMAKE '^de265check: ok'
want libheif && check "and libheif" LIB-CLANG LIB-CMAKE '^heifcheck: ok'
want libjpeg && check "and libjpeg-turbo" LIB-CLANG LIB-CMAKE '^jpegcheck: ok'
want libsqlite && check "and SQLite" LIB-CLANG LIB-CMAKE '^sqlitetest: ok'
want freetype && check "and FreeType" LIB-CLANG LIB-CMAKE '^fttest: ok'
want harfbuzz && check "and HarfBuzz" LIB-CLANG LIB-CMAKE '^hbtest: ok'
want libogg && check "and libogg" LIB-CLANG LIB-CMAKE '^oggtest: ok'
want libvorbis && check "and libvorbis" LIB-CLANG LIB-CMAKE '^vorbistest: ok'
want libflac && check "and libFLAC" LIB-CLANG LIB-CMAKE '^flactest: ok'
want opusfile && check "and opusfile" LIB-CLANG LIB-CMAKE '^optest: ok'
want dr_libs && check "and dr_libs" LIB-CLANG LIB-CMAKE '^drtest: ok'
want libxmp && check "and libxmp" LIB-CLANG LIB-CMAKE '^xmptest: ok'
want physfs && check "and PhysicsFS" LIB-CLANG LIB-CMAKE '^physfstest: ok'
want tinygl && check "and TinyGL" LIB-CLANG LIB-CMAKE '^tinygltest: ok'
want box2d && check "and Box2D" LIB-CLANG LIB-CMAKE '^box2dtest: ok'
want chipmunk2d && check "and Chipmunk2D's" LIB-CLANG LIB-CMAKE '^chipmunktest: ok'
want libnghttp2 && check "and nghttp2" LIB-CLANG LIB-CMAKE '^nghttp2test: ok'
want libcurl && check "and libcurl's" LIB-CLANG LIB-CMAKE '^curltest: ok'
want libssh2 && check "and libssh2's" LIB-CLANG LIB-CMAKE '^ssh2test: ok'
want googletest && check "and GoogleTest" LIB-CLANG LIB-CMAKE '^gtesttest: ok'
want unity && check "and Unity's" LIB-CLANG LIB-CMAKE '^unitytest: ok'
want unity && check "and Unity's fixtures" LIB-CLANG LIB-CMAKE '^unityfixture: ok'
want speexdsp && check "and SpeexDSP" LIB-CLANG LIB-CMAKE '^spxtest: ok'
want fluidsynth && check "and FluidSynth" LIB-CLANG LIB-CMAKE '^fluidsynthtest: ok'
want libmt32emu && check "and libmt32emu" LIB-CLANG LIB-CMAKE '^mt32test: ok'
want sdl2 && check "and SDL 2" LIB-CLANG LIB-CMAKE '^sdl2test: ok'
want sdl3 && check "and SDL 3" LIB-CLANG LIB-CMAKE '^sdl3test: ok'
want sdl2_image && check "and SDL_image" LIB-CLANG LIB-CMAKE '^sdl2imagetest: ok'
want sdl3_image && check "and SDL_image for SDL 3" LIB-CLANG LIB-CMAKE '^sdl3imagetest: ok'
want sdl2_mixer && check "and SDL_mixer" LIB-CLANG LIB-CMAKE '^sdl2mixertest: ok'
want sdl3_mixer && check "and SDL_mixer for SDL 3" LIB-CLANG LIB-CMAKE '^sdl3mixertest: ok'
want sdl2_ttf && check "and SDL_ttf" LIB-CLANG LIB-CMAKE '^sdl2ttftest: ok'
want sdl2_net && check "and SDL_net" LIB-CLANG LIB-CMAKE '^sdl2nettest: ok'
want sdl3_net && check "and SDL_net for SDL 3" LIB-CLANG LIB-CMAKE '^sdl3nettest: ok'
want sdl3_ttf && check "and SDL_ttf for SDL 3" LIB-CLANG LIB-CMAKE '^sdl3ttftest: ok'
want minizip && check "and minizip-ng" LIB-CLANG LIB-CMAKE '^mztest: ok'
want libbz2 && check "CMake finds it" LIB-CMAKE LIB-TAR '^bz2test: ok'
want zlib-ng && check "and zlib-ng" LIB-CMAKE LIB-TAR '^zngtest: ok'
want liblzma && check "and liblzma" LIB-CMAKE LIB-TAR '^lzmatest: ok'
want liblz4 && check "and liblz4" LIB-CMAKE LIB-TAR '^lz4test: ok'
want liblzo && check "and liblzo2" LIB-CMAKE LIB-TAR '^lzotest: ok'
want brotli && check "and Brotli" LIB-CMAKE LIB-TAR '^brtest: ok'
want libarchive && check "and libarchive" LIB-CMAKE LIB-TAR '^arctest: ok'
want pcre2 && check "and PCRE2" LIB-CMAKE LIB-TAR '^pcretest: ok'
want expat && check "and Expat" LIB-CMAKE LIB-TAR '^exptest: ok'
want cjson && check "and cJSON" LIB-CMAKE LIB-TAR '^cjsontest: ok'
want inih && check "and inih" LIB-CMAKE LIB-TAR '^initest: ok'
want inih && check "and INIReader" LIB-CMAKE LIB-TAR '^inirtest: ok'
want libxml2 && check "and libxml2" LIB-CMAKE LIB-TAR '^xml2test: ok'
want pdcurses && check "and PDCurses, as FindCurses finds it" LIB-CMAKE LIB-TAR '^cursestest: ok'
want libpng && check "and libpng, as FindPNG finds it" LIB-CMAKE LIB-TAR '^pngcheck: ok'
want giflib && check "and giflib, as FindGIF finds it" LIB-CMAKE LIB-TAR '^gifcheck: ok'
want libwebp && check "and libwebp" LIB-CMAKE LIB-TAR '^webpcheck: ok'
want libdav1d && check "and dav1d" LIB-CMAKE LIB-TAR '^dav1dcheck: ok'
want libaom && check "and libaom" LIB-CMAKE LIB-TAR '^aomcheck: ok'
want libavif && check "and libavif" LIB-CMAKE LIB-TAR '^avifcheck: ok'
want libkvazaar && check "and kvazaar" LIB-CMAKE LIB-TAR '^kvzcheck: ok'
want libde265 && check "and libde265" LIB-CMAKE LIB-TAR '^de265check: ok'
want libheif && check "and libheif" LIB-CMAKE LIB-TAR '^heifcheck: ok'
want libjpeg && check "and libjpeg-turbo" LIB-CMAKE LIB-TAR '^jpegcheck: ok'
want libsqlite && check "and SQLite" LIB-CMAKE LIB-TAR '^sqlitetest: ok'
want freetype && check "and FreeType" LIB-CMAKE LIB-TAR '^fttest: ok'
want harfbuzz && check "and HarfBuzz" LIB-CMAKE LIB-TAR '^hbtest: ok'
want libogg && check "and libogg" LIB-CMAKE LIB-TAR '^oggtest: ok'
want libvorbis && check "and libvorbis" LIB-CMAKE LIB-TAR '^vorbistest: ok'
want libflac && check "and libFLAC" LIB-CMAKE LIB-TAR '^flactest: ok'
want opusfile && check "and opusfile" LIB-CMAKE LIB-TAR '^optest: ok'
want dr_libs && check "and dr_libs" LIB-CMAKE LIB-TAR '^drtest: ok'
want libxmp && check "and libxmp" LIB-CMAKE LIB-TAR '^xmptest: ok'
want physfs && check "and PhysicsFS" LIB-CMAKE LIB-TAR '^physfstest: ok'
want tinygl && check "and TinyGL" LIB-CMAKE LIB-TAR '^tinygltest: ok'
want box2d && check "and Box2D" LIB-CMAKE LIB-TAR '^box2dtest: ok'
want chipmunk2d && check "and Chipmunk2D's" LIB-CMAKE LIB-TAR '^chipmunktest: ok'
want libnghttp2 && check "and nghttp2" LIB-CMAKE LIB-TAR '^nghttp2test: ok'
want libcurl && check "and libcurl's" LIB-CMAKE LIB-TAR '^curltest: ok'
want libssh2 && check "and libssh2's" LIB-CMAKE LIB-TAR '^ssh2test: ok'
want googletest && check "and GoogleTest" LIB-CMAKE LIB-TAR '^gtesttest: ok'
want unity && check "and Unity's" LIB-CMAKE LIB-TAR '^unitytest: ok'
want unity && check "and Unity's fixtures" LIB-CMAKE LIB-TAR '^unityfixture: ok'
want speexdsp && check "and SpeexDSP" LIB-CMAKE LIB-TAR '^spxtest: ok'
want fluidsynth && check "and FluidSynth" LIB-CMAKE LIB-TAR '^fluidsynthtest: ok'
want libmt32emu && check "and libmt32emu" LIB-CMAKE LIB-TAR '^mt32test: ok'
want sdl2 && check "and SDL 2" LIB-CMAKE LIB-TAR '^sdl2test: ok'
want sdl3 && check "and SDL 3" LIB-CMAKE LIB-TAR '^sdl3test: ok'
want sdl2_image && check "and SDL_image" LIB-CMAKE LIB-TAR '^sdl2imagetest: ok'
want sdl3_image && check "and SDL_image for SDL 3" LIB-CMAKE LIB-TAR '^sdl3imagetest: ok'
want sdl2_mixer && check "and SDL_mixer" LIB-CMAKE LIB-TAR '^sdl2mixertest: ok'
want sdl3_mixer && check "and SDL_mixer for SDL 3" LIB-CMAKE LIB-TAR '^sdl3mixertest: ok'
want sdl2_ttf && check "and SDL_ttf" LIB-CMAKE LIB-TAR '^sdl2ttftest: ok'
want sdl2_net && check "and SDL_net" LIB-CMAKE LIB-TAR '^sdl2nettest: ok'
want sdl3_net && check "and SDL_net for SDL 3" LIB-CMAKE LIB-TAR '^sdl3nettest: ok'
want sdl3_ttf && check "and SDL_ttf for SDL 3" LIB-CMAKE LIB-TAR '^sdl3ttftest: ok'
want minizip && check "and minizip-ng, with the libraries it needs" LIB-CMAKE LIB-TAR '^mztest: ok'
want libarchive && check "CMake lists libarchive's archive" LIB-TAR LIB-DEBUG '^SRC/READONLY\.TXT'
want libarchive && check "and extracts its own" LIB-TAR LIB-DEBUG '^CMake extracts the same'
want libarchive && check "and a 7z one" LIB-TAR LIB-DEBUG '^and from 7z'
want libarchive && check "CPack makes its packages" LIB-TAR LIB-DEBUG '^bz-0\.1\.1-DOS64\.tar\.zst'
want libbz2 && check "DEBUG stops in the library, at its source's line" \
    LIB-DEBUG LIB-NEEDED 'BZ2_bzopen.*bzlib\.c:[0-9]+'
want libbz2 && check "the SDK stays while it is there" LIB-NEEDED LIB-REMOVE 'LIBBZ2'
want libbz2 && check "and it while minizip-ng is" LIB-NEEDED LIB-REMOVE '^minizip-ng keeps it'
want libbz2 && check "removed, its files are gone" LIB-REMOVE LIB-INSTALL '^its files are gone'
want libbz2 && check "and its debug package's" LIB-REMOVE LIB-INSTALL '^its debug package is gone'
want libbz2 && check "the SDK works without it" LIB-REMOVE LIB-INSTALL '^Hello from DOS64!'
want libbz2 && check "nothing links it then" LIB-REMOVE LIB-INSTALL '^no library, no program'
want libbz2 && check "installed again, clang links it" LIB-INSTALL LIB-SETUP-WITH '^bz2test: ok'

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
if want sdl2_image || want sdl3_image || want sdl2_mixer; then
    # The viewers pass over, and the players report, a file they cannot load, such as a wildcard left as typed.
    all_loaded() { ! part LIB-HOST LIB-LIST | grep -a "Couldn't load" >/dev/null; }
    expect "the viewers and players find the files of their wildcards" all_loaded
fi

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
want libbz2 && expect "and the library" has with DEV/LIB/libbz2.a
want libbz2 && expect "and BZIP2RECOVER.EXE" has with DEV/BIN/BZIP2RECOVER.EXE
want zlib-ng && expect "and zlib-ng" has with DEV/LIB/libz-ng.a
want zlib-ng && expect "and MINIGZIP.EXE" has with DEV/BIN/MINIGZIP.EXE
want liblzma && expect "and liblzma" has with DEV/LIB/liblzma.a
want liblzma && expect "and XZ.EXE" has with APPS/BIN/XZ.EXE
want liblz4 && expect "and liblz4" has with DEV/LIB/liblz4.a
want liblz4 && expect "and LZ4.EXE" has with DEV/BIN/LZ4.EXE
want liblzo && expect "and liblzo2" has with DEV/LIB/liblzo2.a
want brotli && expect "and Brotli" has with DEV/LIB/libbrotlienc.a
want brotli && expect "and BROTLI.EXE" has with DEV/BIN/BROTLI.EXE
want libarchive && expect "and libarchive" has with DEV/LIB/libarchive.a
want libarchive && expect "and BSDTAR.EXE" has with DEV/BIN/BSDTAR.EXE
want pcre2 && expect "and PCRE2" has with DEV/LIB/libpcre2-8.a
want pcre2 && expect "and PCRE2GREP.EXE" has with DEV/BIN/PCRE2GREP.EXE
want expat && expect "and Expat" has with DEV/LIB/libexpat.a
want expat && expect "and XMLWF.EXE" has with DEV/BIN/XMLWF.EXE
want cjson && expect "and cJSON" has with DEV/LIB/libcjson.a
want inih && expect "and inih" has with DEV/LIB/libinih.a
want pdcurses && expect "and PDCurses" has with DEV/LIB/libpdcurses.a
want libpng && expect "and libpng" has with DEV/LIB/libpng16.a
want libpng && expect "and PNGFIX.EXE" has with DEV/BIN/PNGFIX.EXE
want giflib && expect "and GIFTOOL.EXE" has with DEV/BIN/GIFTOOL.EXE
want giflib && expect "and giflib" has with DEV/LIB/libgif.a
want libwebp && expect "and CWEBP.EXE" has with DEV/BIN/CWEBP.EXE
want libwebp && expect "and libwebp" has with DEV/LIB/libwebp.a
if want libdav1d; then
    same_md5 "DAV1D.EXE decodes 8 bits as the host does" S8.MD5 "${av1_sums[0]}"
    same_md5 "and 10 bits" S10.MD5 "${av1_sums[1]}"
    same_md5 "and 8 bits without its assembly" C8.MD5 "${av1_sums[0]}"
    same_md5 "and 10 bits without it" C10.MD5 "${av1_sums[1]}"
fi

if want libaom; then
    same_md5 "AOMDEC.EXE decodes 8 bits as the host's dav1d does" A8.MD5 "${av1_sums[0]}"
    same_md5 "and 10 bits" A10.MD5 "${av1_sums[1]}"
    mcopy -n -Q -i "$boot@@1M" ::/AV1/R8.YUV "$state/$name-r8.yuv" 2>/dev/null
    expect "and writes pictures to its redirected output as they are" \
        [ "$(md5sum "$state/$name-r8.yuv" 2>/dev/null | cut -c1-32)" = "${av1_sums[0]}" ]
    mcopy -n -Q -i "$boot@@1M" ::/AV1/E.IVF "$state/$name-e.ivf" 2>/dev/null
    encoded="$(ffmpeg -v error -c:v libdav1d -i "$state/$name-e.ivf" -pix_fmt yuv420p -f md5 - 2>/dev/null |
        sed 's/^MD5=//')"
    same_md5 "what AOMENC.EXE encodes decodes the same on the host" E.MD5 "${encoded:-nothing}"
    mcopy -n -Q -i "$boot@@1M" ::/AV1/F.IVF "$state/$name-f.ivf" 2>/dev/null
    redirected="$(ffmpeg -v error -c:v libdav1d -i "$state/$name-f.ivf" -pix_fmt yuv420p -f md5 - 2>/dev/null |
        sed 's/^MD5=//')"
    same_md5 "and so does what it encodes from its redirected input" F.MD5 "${redirected:-nothing}"
    rm -f "$state/$name-r8.yuv" "$state/$name-e.ivf" "$state/$name-f.ivf"
fi

want libaom && expect "and libaom" has with DEV/LIB/libaom.a
want libaom && expect "and AOMENC.EXE" has with DEV/BIN/AOMENC.EXE
if want libkvazaar; then
    for encoded in K P; do
        mcopy -n -Q -i "$boot@@1M" "::/AV1/$encoded.HVC" "$state/$name-k.hevc" 2>/dev/null
        what="what KVAZAAR.EXE encodes without loss is what it was"
        [ "$encoded" = P ] && what="and through its redirected input and output"
        expect "$what" [ "$(ffmpeg -v error -f hevc -i "$state/$name-k.hevc" -f rawvideo - 2>/dev/null |
            md5sum | cut -c1-32)" = "$source_sum" ]
        rm -f "$state/$name-k.hevc"
    done
fi

want libkvazaar && expect "and kvazaar" has with DEV/LIB/libkvazaar.a
want libkvazaar && expect "and KVAZAAR.EXE" has with DEV/BIN/KVAZAAR.EXE
if want libavif; then
    # The redirected input has several frames, which AVIFDEC.EXE writes to a file each.
    frames=$(for i in $(seq 0 9); do echo "S-000000000$i.Y4M"; done)
    for file in O.PNG $frames S.AVIF GM.PNG; do
        mcopy -n -Q -i "$boot@@1M" "::/AV1/$file" "$state/$name-$file" 2>/dev/null
    done

    expect "AVIFDEC.EXE gets back what AVIFENC.EXE encoded without loss" \
        [ "$(ffmpeg -v error -i "$state/$name-O.PNG" -pix_fmt rgb24 -f rawvideo - 2>/dev/null |
            md5sum | cut -c1-32)" = "$rgb_sum" ]
    expect "also what it read from its redirected input" \
        [ "$(for file in $frames; do ffmpeg -v error -i "$state/$name-$file" -f rawvideo - 2>/dev/null; done |
            md5sum | cut -c1-32)" = "$source_sum" ]
    expect "and the host reads it the same" \
        [ "$(ffmpeg -v error -i "$state/$name-S.AVIF" -map 0:1 -pix_fmt yuv420p -f rawvideo - 2>/dev/null |
            md5sum | cut -c1-32)" = "$source_sum" ]
    expect "AVIFGAINMAPUTIL.EXE makes a gain map and gets it out" [ -s "$state/$name-GM.PNG" ]

    for file in O.PNG $frames S.AVIF GM.PNG; do
        rm -f "$state/$name-$file"
    done
fi

want libavif && expect "and libavif" has with DEV/LIB/libavif.a
want libavif && expect "and AVIFENC.EXE" has with DEV/BIN/AVIFENC.EXE
want libdav1d && expect "and dav1d" has with DEV/LIB/libdav1d.a
want libdav1d && expect "and DAV1D.EXE" has with DEV/BIN/DAV1D.EXE
want libde265 && expect "and libde265" has with DEV/LIB/libde265.a
want libde265 && expect "and DEC265.EXE" has with DEV/BIN/DEC265.EXE
want libheif && expect "and libheif" has with DEV/LIB/libheif.a
want libheif && expect "and HEIF-ENC.EXE" has with DEV/BIN/HEIF-ENC.EXE
want libjpeg && expect "and libjpeg-turbo" has with DEV/LIB/libturbojpeg.a
want libjpeg && expect "and CJPEG.EXE" has with DEV/BIN/CJPEG.EXE
want libxml2 && expect "and libxml2" has with DEV/LIB/libxml2.a
want libxml2 && expect "and XMLLINT.EXE" has with DEV/BIN/XMLLINT.EXE
want freetype && expect "and FreeType" has with DEV/LIB/libfreetype.a
want harfbuzz && expect "and HarfBuzz" has with DEV/LIB/libharfbuzz.a
want libogg && expect "and libogg" has with DEV/LIB/libogg.a
want libvorbis && expect "and libvorbis" has with DEV/LIB/libvorbis.a
want libflac && expect "and libFLAC" has with DEV/LIB/libFLAC.a
want libflac && expect "and FLAC.EXE" has with APPS/BIN/FLAC.EXE
want libopus && expect "and libopus" has with DEV/LIB/libopus.a
want opusfile && expect "and opusfile" has with DEV/LIB/libopusfile.a
want dr_libs && expect "and dr_libs" has with DEV/INCLUDE/dr_flac.h
want libxmp && expect "and libxmp" has with DEV/LIB/libxmp.a
want physfs && expect "and PhysicsFS" has with DEV/LIB/libphysfs.a
want physfs && expect "and test_physfs" has with DEV/BIN/TEST_PHYSFS.EXE
want tinygl && expect "and TinyGL" has with DEV/LIB/libTinyGL.a
want box2d && expect "and Box2D" has with DEV/LIB/libbox2d.a
want chipmunk2d && expect "and Chipmunk2D" has with DEV/LIB/libchipmunk.a
want libnghttp2 && expect "and nghttp2" has with DEV/LIB/libnghttp2.a
want libcurl && expect "and libcurl" has with DEV/LIB/libcurl.a
want libcurl && expect "and CURL.EXE" has with APPS/BIN/CURL.EXE
want libcurl && expect "with its manual" has with APPS/CURL/CURL.TXT
want speexdsp && expect "and SpeexDSP" has with DEV/LIB/libspeexdsp.a
want fluidsynth && expect "and FluidSynth" has with DEV/LIB/libfluidsynth.a
want libmt32emu && expect "and libmt32emu" has with DEV/LIB/libmt32emu.a
want sdl2 && expect "and SDL 2" has with DEV/LIB/libSDL2.a
want sdl3 && expect "and SDL 3" has with DEV/LIB/libSDL3.a
want sdl2_image && expect "and SDL_image" has with DEV/LIB/libSDL2_image.a
want sdl2_image && expect "and SHOWIMAGE.EXE" has with DEV/BIN/SHOWIMAGE.EXE
want sdl3_image && expect "and SDL_image for SDL 3" has with DEV/LIB/libSDL3_image.a
want sdl3_image && expect "and SHOWIMAGE3.EXE" has with DEV/BIN/SHOWIMAGE3.EXE
want sdl2_mixer && expect "and SDL_mixer" has with DEV/LIB/libSDL2_mixer.a
want sdl2_mixer && expect "and PLAYMUS.EXE" has with DEV/BIN/PLAYMUS.EXE
want sdl3_mixer && expect "and SDL_mixer for SDL 3" has with DEV/LIB/libSDL3_mixer.a
want sdl2_ttf && expect "and SDL_ttf" has with DEV/LIB/libSDL2_ttf.a
want sdl2_net && expect "and SDL_net" has with DEV/LIB/libSDL2_net.a
want sdl3_net && expect "and SDL_net for SDL 3" has with DEV/LIB/libSDL3_net.a
want sdl3_net && expect "and its echo-server" has with DEV/BIN/ECHO-SERVER.EXE
want sdl3_ttf && expect "and SDL_ttf for SDL 3" has with DEV/LIB/libSDL3_ttf.a
want sdl3_ttf && expect "and SHOWFONT.EXE" has with DEV/BIN/SHOWFONT.EXE
want minizip && expect "and minizip-ng" has with DEV/LIB/libminizip.a
want minizip && expect "and MINIZIP.EXE" has with DEV/BIN/MINIZIP.EXE
want libsqlite && expect "and SQLite" has with DEV/LIB/libsqlite3.a
want libsqlite && expect "and its shell" has with APPS/BIN/SQLITE3.EXE
want libsqlite && expect "which is there without the SDK" has without APPS/BIN/SQLITE3.EXE
want libsqlite && expect "with \APPS\BIN in the PATH" appsinpath without
{ want libbz2 || want libsqlite; } && expect "SETUP /WITHOUT:SDK installs DOS64" has without DOS64.SYS
{ want libbz2 || want libsqlite; } && expect "and not the SDK" lacks without DEV/BIN/CLANG.EXE
want libbz2 && expect "nor the library" lacks without DEV/LIB/libbz2.a

# The archives that \TESTS\MZTEST left, read by the host's 7-Zip, which knows none of its mistakes. Its zstd is only in
# some builds of it, and is left out.
if want libvorbis && command -v ffmpeg >/dev/null; then
    mcopy -n -Q -i "$boot@@1M" ::/BZ/VORBIS.OGG "$state/$name-vorbis.ogg"
    expect "ffmpeg decodes VORBIS.OGG" ffmpeg -v error -xerror -i "$state/$name-vorbis.ogg" -f null -
    rm -f "$state/$name-vorbis.ogg"
fi

if want libflac && command -v ffmpeg >/dev/null; then
    for file in FLAC.FLA FLAC.OGA W2.FLA; do
        mcopy -n -Q -i "$boot@@1M" "::/BZ/$file" "$state/$name-$file"
        expect "ffmpeg decodes $file" ffmpeg -v error -xerror -i "$state/$name-$file" -f null -
        rm -f "$state/$name-$file"
    done
fi

if want opusfile && command -v ffmpeg >/dev/null; then
    mcopy -n -Q -i "$boot@@1M" ::/BZ/TONE.OPS "$state/$name-tone.opus"
    expect "ffmpeg decodes TONE.OPS" ffmpeg -v error -xerror -i "$state/$name-tone.opus" -f null -
    rm -f "$state/$name-tone.opus"
fi

if want minizip && command -v 7z >/dev/null; then
    rm -rf "$state/$name-zips"
    mkdir "$state/$name-zips"
    mcopy -s -n -Q -i "$boot@@1M" ::/BZ/MZTEST.DIR "$state/$name-zips" || true

    for zip in STORE DEFLATE BZIP2 LZMA XZ PKCRYPT AES OLD; do
        expect "7-Zip reads $zip.ZIP" 7z t -pdos "$state/$name-zips/MZTEST.DIR/$zip.ZIP" -bso0 -bse0
    done

    rm -rf "$state/$name-zips"
fi

# And the files LZMATEST left, read by the host's xz.
if want liblzma && command -v xz >/dev/null; then
    for file in LZMATEST.XZ LZMATEST.LZM; do
        mcopy -n -Q -i "$boot@@1M" "::/BZ/$file" "$state/$name-$file"
        expect "xz reads $file" xz -t --format=auto "$state/$name-$file"
        rm -f "$state/$name-$file"
    done
fi

if want liblz4 && command -v lz4 >/dev/null; then
    mcopy -n -Q -i "$boot@@1M" ::/BZ/LZ4TEST.LZ4 "$state/$name.lz4"
    expect "lz4 reads LZ4TEST.LZ4" lz4 -t -q "$state/$name.lz4"
    rm -f "$state/$name.lz4"
fi

if want brotli && command -v brotli >/dev/null; then
    mcopy -n -Q -i "$boot@@1M" ::/BZ/BRTEST.BR "$state/$name.br"
    expect "brotli reads BRTEST.BR" brotli -t "$state/$name.br"
    rm -f "$state/$name.br"
fi

# What libarchive wrote, the SDK's and CMake's, read by the host's 7-Zip and, for the formats it lacks, bsdtar. The text
# of an mtree specification names the files beside it.
if want libarchive && command -v 7z >/dev/null; then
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

# Each package's documentation; SQLite's amalgamation comes with none.
for lib in "${selected[@]}"; do
    [ "$lib" = libsqlite ] || expect "and $lib's documentation" has with "DEV/DOCS/${lib^^}"
done

if [ "$failures" -ne 0 ]; then
    echo "FAIL: $failures checks; see $log"
    exit 1
fi

rm -f "$boot" "$vars" "$state/$name-with.img" "$state/$name-without.img" "$state/$name-autoexec.bat" \
    "$state/$name-cmake.txt" "$state/$name-debug.txt" "$state/$name-config.sys" \
    "$state/$name-shell.sql" "$state/$name-jpeg.bat" "$state/$name-jpeg.sums"
echo "PASS"