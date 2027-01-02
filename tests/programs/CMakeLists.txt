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
# Runtime test programs, run from the debug monitor in LEMU. They use a minimal crt0 until the SDK has its own (M7).

set(DOS64_TEST_PROGRAMS
    aliases cfginfo cfgmenu child chrtest commit console critical ctrlc devices dirs diskio dpmitest drvtest extents
    files fwtables graphics handles keys linein parent pibtest polltest query rawfd refresh system tsr uefivar vectest
    video wxtest)

foreach(program ${DOS64_TEST_PROGRAMS})
    string(TOUPPER ${program} name)
    dos64_add_program(${program} crt0.c ${program}.c)
    set_target_properties(${program} PROPERTIES OUTPUT_NAME ${name})
    target_include_directories(${program} PRIVATE "${PROJECT_SOURCE_DIR}/kernel/include")
    dos64_stage_file(TARGET ${program} DESTINATION TESTS/${name}.EXE)
endforeach()

# DLLs and thread-local storage: DLLTEST imports from TESTDLL, and NODLL from GONEDLL, which is never staged. DBGTEST
# imports from TESTDLL too, and is what DEBUG's watchpoints are tried on.
foreach(library testdll gonedll)
    string(TOUPPER ${library} name)
    dos64_add_library(${library} tls.c ${library}.c)
    set_target_properties(${library} PROPERTIES OUTPUT_NAME ${name})
    target_include_directories(${library} PRIVATE "${PROJECT_SOURCE_DIR}/kernel/include")
endforeach()

dos64_stage_file(TARGET testdll DESTINATION TESTS/TESTDLL.DLL)

foreach(program dlltest dllloop nodll dbgtest)
    string(TOUPPER ${program} name)
    dos64_add_program(${program} crt0.c tls.c ${program}.c)
    set_target_properties(${program} PROPERTIES OUTPUT_NAME ${name})
    target_include_directories(${program} PRIVATE "${PROJECT_SOURCE_DIR}/kernel/include")
    dos64_stage_file(TARGET ${program} DESTINATION TESTS/${name}.EXE)
endforeach()

# CodeView in a PDB beside the program, instead of DWARF, for DEBUG's reader of PDB files.
dos64_add_program(pdbtest crt0.c pdbtest.c)
set_target_properties(pdbtest PROPERTIES OUTPUT_NAME PDBTEST)
target_include_directories(pdbtest PRIVATE "${PROJECT_SOURCE_DIR}/kernel/include")
target_compile_options(pdbtest PRIVATE -g -gcodeview)
target_link_options(pdbtest PRIVATE "LINKER:--pdb=${CMAKE_CURRENT_BINARY_DIR}/PDBTEST.PDB")
# The link writes the PDB: Ninja learns it from there.
add_custom_command(TARGET pdbtest POST_BUILD BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/PDBTEST.PDB"
                   COMMAND "${CMAKE_COMMAND}" -E true)
dos64_stage_file(TARGET pdbtest DESTINATION TESTS/PDBTEST.EXE)
dos64_stage_file(FILE "${CMAKE_CURRENT_BINARY_DIR}/PDBTEST.PDB" DESTINATION TESTS/PDBTEST.PDB DEPENDS pdbtest)

dos64_link_library(dlltest testdll)
dos64_link_library(dbgtest testdll)
dos64_link_library(nodll gonedll)

# Programs built with the SDK, as its users build theirs.
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(filesys "${PROJECT_SOURCE_DIR}/tests/sdk/filesys" FILESYS.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/filesys/FILESYS.EXE" DESTINATION TESTS/FILESYS.EXE
                     DEPENDS sdk-program-filesys)
    dos64_add_sdk_program(nettest "${PROJECT_SOURCE_DIR}/tests/sdk/nettest" NETTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/nettest/NETTEST.EXE" DESTINATION TESTS/NETTEST.EXE
                     DEPENDS sdk-program-nettest)
    dos64_add_sdk_program(audiotest "${PROJECT_SOURCE_DIR}/tests/sdk/audiotest" AUDIOTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/audiotest/AUDIOTEST.EXE" DESTINATION TESTS/AUDIOTEST.EXE
                     DEPENDS sdk-program-audiotest)
    dos64_add_sdk_program(apptest "${PROJECT_SOURCE_DIR}/tests/sdk/apptest" APPTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/apptest/APPTEST.EXE" DESTINATION TESTS/APPTEST.EXE
                     DEPENDS sdk-program-apptest)
    dos64_add_sdk_program(dbgsrc "${PROJECT_SOURCE_DIR}/tests/sdk/dbgsrc" DBGSRC.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/dbgsrc/DBGSRC.EXE" DESTINATION TESTS/DBGSRC.EXE
                     DEPENDS sdk-program-dbgsrc)
    # Its source beside it, where DEBUG looks for the lines it shows.
    dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/tests/sdk/dbgsrc/dbgsrc.c" DESTINATION TESTS/DBGSRC.C)
    dos64_add_sdk_program(timetest "${PROJECT_SOURCE_DIR}/tests/sdk/timetest" TIMETEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/timetest/TIMETEST.EXE" DESTINATION TESTS/TIMETEST.EXE
                     DEPENDS sdk-program-timetest)
    dos64_add_sdk_program(sharetest "${PROJECT_SOURCE_DIR}/tests/sdk/sharetest" SHARETEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sharetest/SHARETEST.EXE" DESTINATION TESTS/SHARETEST.EXE
                     DEPENDS sdk-program-sharetest)
    dos64_add_sdk_program(ifstest "${PROJECT_SOURCE_DIR}/tests/sdk/ifstest" IFSTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/ifstest/IFSTEST.EXE" DESTINATION TESTS/IFSTEST.EXE
                     DEPENDS sdk-program-ifstest)
    dos64_add_sdk_program(floptest "${PROJECT_SOURCE_DIR}/tests/sdk/floptest" FLOPTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/floptest/FLOPTEST.EXE" DESTINATION TESTS/FLOPTEST.EXE
                     DEPENDS sdk-program-floptest)
    dos64_add_sdk_program(mouse7 "${PROJECT_SOURCE_DIR}/tests/sdk/mouse7" MOUSE7.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/mouse7/MOUSE7.EXE" DESTINATION TESTS/MOUSE7.EXE
                     DEPENDS sdk-program-mouse7)
    dos64_add_sdk_program(nlstest "${PROJECT_SOURCE_DIR}/tests/sdk/nlstest" NLSTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/nlstest/NLSTEST.EXE" DESTINATION TESTS/NLSTEST.EXE
                     DEPENDS sdk-program-nlstest)
    dos64_add_sdk_program(clibtest "${PROJECT_SOURCE_DIR}/tests/sdk/clibtest" CLIBTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/clibtest/CLIBTEST.EXE" DESTINATION TESTS/CLIBTEST.EXE
                     DEPENDS sdk-program-clibtest)
    dos64_add_sdk_program(cpptest "${PROJECT_SOURCE_DIR}/tests/sdk/cpptest" CPPTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/cpptest/CPPTEST.EXE" DESTINATION TESTS/CPPTEST.EXE
                     DEPENDS sdk-program-cpptest)
    dos64_add_sdk_program(holdtest "${PROJECT_SOURCE_DIR}/tests/sdk/holdtest" HOLDTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/holdtest/HOLDTEST.EXE" DESTINATION TESTS/HOLDTEST.EXE
                     DEPENDS sdk-program-holdtest)
    dos64_add_sdk_program(printtest "${PROJECT_SOURCE_DIR}/tests/sdk/printtest" PRINTTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/printtest/PRINTTEST.EXE" DESTINATION TESTS/PRINTTEST.EXE
                     DEPENDS sdk-program-printtest)
    dos64_add_sdk_program(hwtest "${PROJECT_SOURCE_DIR}/tests/sdk/hwtest" HWTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/hwtest/HWTEST.EXE" DESTINATION TESTS/HWTEST.EXE
                     DEPENDS sdk-program-hwtest)
    dos64_add_sdk_program(wifitest "${PROJECT_SOURCE_DIR}/tests/sdk/wifitest" WIFITEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/wifitest/WIFITEST.EXE" DESTINATION TESTS/WIFITEST.EXE
                     DEPENDS sdk-program-wifitest)
    dos64_add_sdk_program(drvfail "${PROJECT_SOURCE_DIR}/tests/sdk/drvfail" DRVFAIL.SYS)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/drvfail/DRVFAIL.SYS" DESTINATION TESTS/DRVFAIL.SYS
                     DEPENDS sdk-program-drvfail)
    dos64_add_sdk_program(chrioctl "${PROJECT_SOURCE_DIR}/tests/sdk/chrioctl" CHRIOCTL.SYS)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/chrioctl/CHRIOCTL.SYS" DESTINATION TESTS/CHRIOCTL.SYS
                     DEPENDS sdk-program-chrioctl)
    dos64_add_sdk_program(resvtest "${PROJECT_SOURCE_DIR}/tests/sdk/resvtest" RESVTEST.SYS)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/resvtest/RESVTEST.SYS" DESTINATION TESTS/RESVTEST.SYS
                     DEPENDS sdk-program-resvtest)
    dos64_add_sdk_program(testfs "${PROJECT_SOURCE_DIR}/tests/sdk/testfs" TESTFS.IFS)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/testfs/TESTFS.IFS" DESTINATION TESTS/TESTFS.IFS
                     DEPENDS sdk-program-testfs)
    dos64_add_sdk_program(tlstest "${PROJECT_SOURCE_DIR}/tests/sdk/tlstest" TLSTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/tlstest/TLSTEST.EXE" DESTINATION TESTS/TLSTEST.EXE
                     DEPENDS sdk-program-tlstest)
    dos64_add_sdk_program(ztest "${PROJECT_SOURCE_DIR}/tests/sdk/ztest" ZTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/ztest/ZTEST.EXE" DESTINATION TESTS/ZTEST.EXE
                     DEPENDS sdk-program-ztest)

    # The SDK's optional libraries (sdk/libraries).
    dos64_add_sdk_program(bz2test "${PROJECT_SOURCE_DIR}/tests/sdk/bz2test" BZ2TEST.EXE LIBRARIES LIBBZ2)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/bz2test/BZ2TEST.EXE" DESTINATION TESTS/BZ2TEST.EXE
                     DEPENDS sdk-program-bz2test)
    dos64_add_sdk_program(zngtest "${PROJECT_SOURCE_DIR}/tests/sdk/zngtest" ZNGTEST.EXE LIBRARIES ZLIB-NG)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/zngtest/ZNGTEST.EXE" DESTINATION TESTS/ZNGTEST.EXE
                     DEPENDS sdk-program-zngtest)
    dos64_add_sdk_program(lzmatest "${PROJECT_SOURCE_DIR}/tests/sdk/lzmatest" LZMATEST.EXE LIBRARIES LIBLZMA)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/lzmatest/LZMATEST.EXE" DESTINATION TESTS/LZMATEST.EXE
                     DEPENDS sdk-program-lzmatest)
    dos64_add_sdk_program(lz4test "${PROJECT_SOURCE_DIR}/tests/sdk/lz4test" LZ4TEST.EXE LIBRARIES LIBLZ4)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/lz4test/LZ4TEST.EXE" DESTINATION TESTS/LZ4TEST.EXE
                     DEPENDS sdk-program-lz4test)
    dos64_add_sdk_program(lzotest "${PROJECT_SOURCE_DIR}/tests/sdk/lzotest" LZOTEST.EXE LIBRARIES LIBLZO)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/lzotest/LZOTEST.EXE" DESTINATION TESTS/LZOTEST.EXE
                     DEPENDS sdk-program-lzotest)
    dos64_add_sdk_program(brtest "${PROJECT_SOURCE_DIR}/tests/sdk/brtest" BRTEST.EXE LIBRARIES BROTLI)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/brtest/BRTEST.EXE" DESTINATION TESTS/BRTEST.EXE
                     DEPENDS sdk-program-brtest)
    dos64_add_sdk_program(arctest "${PROJECT_SOURCE_DIR}/tests/sdk/arctest" ARCTEST.EXE LIBRARIES LIBARCHIVE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/arctest/ARCTEST.EXE" DESTINATION TESTS/ARCTEST.EXE
                     DEPENDS sdk-program-arctest)
    dos64_add_sdk_program(pcretest "${PROJECT_SOURCE_DIR}/tests/sdk/pcretest" PCRETEST.EXE PCREJIT.EXE
                          LIBRARIES PCRE2)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/pcretest/PCRETEST.EXE" DESTINATION TESTS/PCRETEST.EXE
                     DEPENDS sdk-program-pcretest)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/pcretest/PCREJIT.EXE" DESTINATION TESTS/PCREJIT.EXE
                     DEPENDS sdk-program-pcretest)
    dos64_add_sdk_program(exptest "${PROJECT_SOURCE_DIR}/tests/sdk/exptest" EXPTEST.EXE EXPSUITE.EXE LIBRARIES EXPAT)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/exptest/EXPTEST.EXE" DESTINATION TESTS/EXPTEST.EXE
                     DEPENDS sdk-program-exptest)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/exptest/EXPSUITE.EXE" DESTINATION TESTS/EXPSUITE.EXE
                     DEPENDS sdk-program-exptest)
    dos64_add_sdk_program(xml2test "${PROJECT_SOURCE_DIR}/tests/sdk/xml2test" XML2TEST.EXE LIBRARIES LIBXML2)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/xml2test/XML2TEST.EXE" DESTINATION TESTS/XML2TEST.EXE
                     DEPENDS sdk-program-xml2test)

    # libxml2's own tests.
    set(xml2_suite XML2RUN XML2PARS XML2CAT XML2API XML2CHAR XML2DICT)
    list(TRANSFORM xml2_suite APPEND .EXE)
    dos64_add_sdk_program(xml2suite "${PROJECT_SOURCE_DIR}/tests/sdk/xml2suite" ${xml2_suite})

    foreach(test IN LISTS xml2_suite)
        dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/xml2suite/${test}" DESTINATION TESTS/${test}
                         DEPENDS sdk-program-xml2suite)
    endforeach()

    dos64_add_sdk_program(cjsontest "${PROJECT_SOURCE_DIR}/tests/sdk/cjsontest" CJSONTEST.EXE LIBRARIES CJSON)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/cjsontest/CJSONTEST.EXE" DESTINATION TESTS/CJSONTEST.EXE
                     DEPENDS sdk-program-cjsontest)

    dos64_add_sdk_program(cursestest "${PROJECT_SOURCE_DIR}/tests/sdk/cursestest" CURSESTEST.EXE LIBRARIES PDCURSES)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/cursestest/CURSESTEST.EXE"
                     DESTINATION TESTS/CURSESTEST.EXE DEPENDS sdk-program-cursestest)

    dos64_add_sdk_program(pngcheck "${PROJECT_SOURCE_DIR}/tests/sdk/pngcheck" PNGCHECK.EXE LIBRARIES LIBPNG)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/pngcheck/PNGCHECK.EXE" DESTINATION TESTS/PNGCHECK.EXE
                     DEPENDS sdk-program-pngcheck)

    # libpng's own tests.
    set(png_suite pngtest pnggetset pngvalid pngstest pngunknown pngimage)
    list(TRANSFORM png_suite APPEND .EXE)
    dos64_add_sdk_program(pngsuite "${PROJECT_SOURCE_DIR}/tests/sdk/pngsuite" ${png_suite})

    foreach(test IN LISTS png_suite)
        dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/pngsuite/${test}" DESTINATION TESTS/PNG/${test}
                         DEPENDS sdk-program-pngsuite)
    endforeach()

    dos64_add_sdk_program(gifcheck "${PROJECT_SOURCE_DIR}/tests/sdk/gifcheck" GIFCHECK.EXE LIBRARIES GIFLIB)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/gifcheck/GIFCHECK.EXE" DESTINATION TESTS/GIFCHECK.EXE
                     DEPENDS sdk-program-gifcheck)

    # The programs that only giflib's tests use.
    set(gif_suite gif2rgb gifecho giffilter gifsponge gifwedge)
    list(TRANSFORM gif_suite APPEND .EXE)
    dos64_add_sdk_program(gifsuite "${PROJECT_SOURCE_DIR}/tests/sdk/gifsuite" ${gif_suite})

    foreach(test IN LISTS gif_suite)
        dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/gifsuite/${test}" DESTINATION TESTS/GIF/${test}
                         DEPENDS sdk-program-gifsuite)
    endforeach()

    dos64_add_sdk_program(webpcheck "${PROJECT_SOURCE_DIR}/tests/sdk/webpcheck" WEBPCHEK.EXE LIBRARIES LIBWEBP)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/webpcheck/WEBPCHEK.EXE" DESTINATION TESTS/WEBPCHEK.EXE
                     DEPENDS sdk-program-webpcheck)

    dos64_add_sdk_program(dav1dcheck "${PROJECT_SOURCE_DIR}/tests/sdk/dav1dcheck" DAV1DCHK.EXE LIBRARIES LIBDAV1D)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/dav1dcheck/DAV1DCHK.EXE" DESTINATION TESTS/DAV1DCHK.EXE
                     DEPENDS sdk-program-dav1dcheck)

    dos64_add_sdk_program(aomcheck "${PROJECT_SOURCE_DIR}/tests/sdk/aomcheck" AOMCHECK.EXE LIBRARIES LIBAOM)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/aomcheck/AOMCHECK.EXE" DESTINATION TESTS/AOMCHECK.EXE
                     DEPENDS sdk-program-aomcheck)

    dos64_add_sdk_program(avifcheck "${PROJECT_SOURCE_DIR}/tests/sdk/avifcheck" AVIFCHCK.EXE LIBRARIES LIBAVIF)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/avifcheck/AVIFCHCK.EXE" DESTINATION TESTS/AVIFCHCK.EXE
                     DEPENDS sdk-program-avifcheck)

    dos64_add_sdk_program(de265check "${PROJECT_SOURCE_DIR}/tests/sdk/de265check" DE265CHK.EXE LIBRARIES LIBDE265)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/de265check/DE265CHK.EXE" DESTINATION TESTS/DE265CHK.EXE
                     DEPENDS sdk-program-de265check)

    dos64_add_sdk_program(kvzcheck "${PROJECT_SOURCE_DIR}/tests/sdk/kvzcheck" KVZCHECK.EXE
                          LIBRARIES LIBKVAZAAR LIBDE265)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/kvzcheck/KVZCHECK.EXE" DESTINATION TESTS/KVZCHECK.EXE
                     DEPENDS sdk-program-kvzcheck)

    dos64_add_sdk_program(heifcheck "${PROJECT_SOURCE_DIR}/tests/sdk/heifcheck" HEIFCHEK.EXE LIBRARIES LIBHEIF)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/heifcheck/HEIFCHEK.EXE" DESTINATION TESTS/HEIFCHEK.EXE
                     DEPENDS sdk-program-heifcheck)

    # libheif's own tests.
    dos64_add_sdk_program(heifsuite "${PROJECT_SOURCE_DIR}/tests/sdk/heifsuite" HEIFSUIT.EXE HEIFSUI2.EXE
                          LIBRARIES LIBHEIF)

    foreach(test IN ITEMS HEIFSUIT.EXE HEIFSUI2.EXE)
        dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/heifsuite/${test}" DESTINATION TESTS/${test}
                         DEPENDS sdk-program-heifsuite)
    endforeach()

    dos64_add_sdk_program(jpegcheck "${PROJECT_SOURCE_DIR}/tests/sdk/jpegcheck" JPEGCHEK.EXE LIBRARIES LIBJPEG)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/jpegcheck/JPEGCHEK.EXE" DESTINATION TESTS/JPEGCHEK.EXE
                     DEPENDS sdk-program-jpegcheck)

    # libjpeg-turbo's build of its tools with its tests, whose list jpeg-tests.py reads: the tests run the tools that the
    # library's package has.
    set(jpeg_tools cjpeg djpeg jpegtran)
    set(jpeg_outputs ${jpeg_tools})
    set(jpeg_targets ${jpeg_tools})
    list(TRANSFORM jpeg_outputs APPEND -static.exe)
    list(TRANSFORM jpeg_targets APPEND -static)
    dos64_add_sdk_program(jpegsuite "${DOS64_SDK_DIR}/libraries/libjpeg/source" ${jpeg_outputs}
                          TARGETS ${jpeg_targets} DEPENDS sdk-library-libjpeg
                          CMAKE_ARGS -DENABLE_SHARED=OFF -DREQUIRE_SIMD=ON -DWITH_SYSTEM_ZLIB=ON
                                     "-DDOS64_SDK_NASM=${DOS64_SDK_DIR}/host-nasm/nasm" -DCMAKE_C_FLAGS=-DNO_PUTENV)

    # cJSON's own tests.
    set(cjson_suite parse_examples parse_number parse_hex4 parse_string parse_array parse_object parse_value
        print_string print_number print_array print_object print_value misc_tests parse_with_opts compare_tests
        cjson_add readme_examples minify_tests json_patch_tests old_utils_tests misc_utils_tests)
    list(TRANSFORM cjson_suite APPEND .EXE)
    dos64_add_sdk_program(cjsonsuite "${PROJECT_SOURCE_DIR}/tests/sdk/cjsonsuite" ${cjson_suite})

    foreach(test IN LISTS cjson_suite)
        dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/cjsonsuite/${test}" DESTINATION TESTS/CJSON/${test}
                         DEPENDS sdk-program-cjsonsuite)
    endforeach()

    dos64_add_sdk_program(initest "${PROJECT_SOURCE_DIR}/tests/sdk/initest" INITEST.EXE INIRTEST.EXE LIBRARIES INIH)

    foreach(test INITEST.EXE INIRTEST.EXE)
        dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/initest/${test}" DESTINATION TESTS/${test}
                         DEPENDS sdk-program-initest)
    endforeach()

    # inih's own tests.
    set(inih_suite multi multi_max_line single disallow_inline_comments stop_on_first_error handler_lineno string heap
        heap_max_line heap_realloc heap_realloc_max_line heap_string call_handler_on_new_section allow_no_value alloc
        file_error)
    list(TRANSFORM inih_suite PREPEND unittest_)
    list(APPEND inih_suite INIReaderExample INIReaderExampleErrors)
    list(TRANSFORM inih_suite APPEND .EXE)
    dos64_add_sdk_program(inihsuite "${PROJECT_SOURCE_DIR}/tests/sdk/inihsuite" ${inih_suite})

    foreach(test IN LISTS inih_suite)
        dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/inihsuite/${test}" DESTINATION TESTS/INIH/${test}
                         DEPENDS sdk-program-inihsuite)
    endforeach()

    dos64_add_sdk_program(sqlitetest "${PROJECT_SOURCE_DIR}/tests/sdk/sqlitetest" SQLITETEST.EXE LIBRARIES LIBSQLITE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sqlitetest/SQLITETEST.EXE" DESTINATION TESTS/SQLITETEST.EXE
                     DEPENDS sdk-program-sqlitetest)

    # SQLite's speedtest1.
    dos64_add_sdk_program(sqlitespeed "${PROJECT_SOURCE_DIR}/tests/sdk/sqlitespeed" SPEEDTST.EXE LIBRARIES LIBSQLITE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sqlitespeed/SPEEDTST.EXE" DESTINATION TESTS/SPEEDTST.EXE
                     DEPENDS sdk-program-sqlitespeed)

    dos64_add_sdk_program(fttest "${PROJECT_SOURCE_DIR}/tests/sdk/fttest" FTTEST.EXE LIBRARIES FREETYPE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/fttest/FTTEST.EXE" DESTINATION TESTS/FTTEST.EXE
                     DEPENDS sdk-program-fttest)
    dos64_add_sdk_program(hbtest "${PROJECT_SOURCE_DIR}/tests/sdk/hbtest" HBTEST.EXE LIBRARIES HARFBUZZ)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/hbtest/HBTEST.EXE" DESTINATION TESTS/HBTEST.EXE
                     DEPENDS sdk-program-hbtest)
    dos64_add_sdk_program(oggtest "${PROJECT_SOURCE_DIR}/tests/sdk/oggtest" OGGTEST.EXE LIBRARIES LIBOGG)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/oggtest/OGGTEST.EXE" DESTINATION TESTS/OGGTEST.EXE
                     DEPENDS sdk-program-oggtest)
    dos64_add_sdk_program(vorbistest "${PROJECT_SOURCE_DIR}/tests/sdk/vorbistest" VORBISTEST.EXE LIBRARIES LIBVORBIS)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/vorbistest/VORBISTEST.EXE"
                     DESTINATION TESTS/VORBISTEST.EXE DEPENDS sdk-program-vorbistest)
    dos64_add_sdk_program(flactest "${PROJECT_SOURCE_DIR}/tests/sdk/flactest" FLACTEST.EXE LIBRARIES LIBFLAC)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/flactest/FLACTEST.EXE"
                     DESTINATION TESTS/FLACTEST.EXE DEPENDS sdk-program-flactest)
    dos64_add_sdk_program(optest "${PROJECT_SOURCE_DIR}/tests/sdk/optest" OPTEST.EXE LIBRARIES OPUSFILE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/optest/OPTEST.EXE"
                     DESTINATION TESTS/OPTEST.EXE DEPENDS sdk-program-optest)
    dos64_add_sdk_program(drtest "${PROJECT_SOURCE_DIR}/tests/sdk/drtest" DRTEST.EXE LIBRARIES DR_LIBS)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/drtest/DRTEST.EXE"
                     DESTINATION TESTS/DRTEST.EXE DEPENDS sdk-program-drtest)
    dos64_add_sdk_program(xmptest "${PROJECT_SOURCE_DIR}/tests/sdk/xmptest" XMPTEST.EXE LIBRARIES LIBXMP)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/xmptest/XMPTEST.EXE"
                     DESTINATION TESTS/XMPTEST.EXE DEPENDS sdk-program-xmptest)
    dos64_add_sdk_program(spxtest "${PROJECT_SOURCE_DIR}/tests/sdk/spxtest" SPXTEST.EXE LIBRARIES SPEEXDSP)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/spxtest/SPXTEST.EXE"
                     DESTINATION TESTS/SPXTEST.EXE DEPENDS sdk-program-spxtest)
    dos64_add_sdk_program(fluidsynthtest "${PROJECT_SOURCE_DIR}/tests/sdk/fluidsynthtest" FSTEST.EXE
                          LIBRARIES FLUIDSYNTH)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/fluidsynthtest/FSTEST.EXE"
                     DESTINATION TESTS/FSTEST.EXE DEPENDS sdk-program-fluidsynthtest)
    dos64_add_sdk_program(mt32test "${PROJECT_SOURCE_DIR}/tests/sdk/mt32test" MT32TEST.EXE LIBRARIES LIBMT32EMU)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/mt32test/MT32TEST.EXE"
                     DESTINATION TESTS/MT32TEST.EXE DEPENDS sdk-program-mt32test)
    dos64_add_sdk_program(sdl2test "${PROJECT_SOURCE_DIR}/tests/sdk/sdl2test" SDL2TEST.EXE LIBRARIES SDL2)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl2test/SDL2TEST.EXE" DESTINATION TESTS/SDL2TEST.EXE
                     DEPENDS sdk-program-sdl2test)
    dos64_add_sdk_program(sdl2demo "${PROJECT_SOURCE_DIR}/sdk/libraries/sdl2/sample" SDL2DEMO.EXE LIBRARIES SDL2)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl2demo/SDL2DEMO.EXE" DESTINATION TESTS/SDL2DEMO.EXE
                     DEPENDS sdk-program-sdl2demo)
    dos64_add_sdk_program(sdl2imagetest "${PROJECT_SOURCE_DIR}/tests/sdk/sdl2imagetest" SDL2IMG.EXE
                          LIBRARIES SDL2 SDL2_IMAGE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl2imagetest/SDL2IMG.EXE" DESTINATION TESTS/SDL2IMG.EXE
                     DEPENDS sdk-program-sdl2imagetest)
    dos64_add_sdk_program(sdl3imagetest "${PROJECT_SOURCE_DIR}/tests/sdk/sdl3imagetest" SDL3IMG.EXE
                          LIBRARIES SDL3 SDL3_IMAGE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl3imagetest/SDL3IMG.EXE" DESTINATION TESTS/SDL3IMG.EXE
                     DEPENDS sdk-program-sdl3imagetest)
    dos64_add_sdk_program(sdl2mixertest "${PROJECT_SOURCE_DIR}/tests/sdk/sdl2mixertest" SDL2MIX.EXE
                          LIBRARIES SDL2 SDL2_MIXER)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl2mixertest/SDL2MIX.EXE" DESTINATION TESTS/SDL2MIX.EXE
                     DEPENDS sdk-program-sdl2mixertest)
    dos64_add_sdk_program(sdl2ttftest "${PROJECT_SOURCE_DIR}/tests/sdk/sdl2ttftest" SDL2TTF.EXE
                          LIBRARIES SDL2 SDL2_TTF)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl2ttftest/SDL2TTF.EXE" DESTINATION TESTS/SDL2TTF.EXE
                     DEPENDS sdk-program-sdl2ttftest)
    dos64_add_sdk_program(sdl2nettest "${PROJECT_SOURCE_DIR}/tests/sdk/sdl2nettest" SDL2NET.EXE
                          LIBRARIES SDL2 SDL2_NET)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl2nettest/SDL2NET.EXE" DESTINATION TESTS/SDL2NET.EXE
                     DEPENDS sdk-program-sdl2nettest)
    dos64_add_sdk_program(sdl3nettest "${PROJECT_SOURCE_DIR}/tests/sdk/sdl3nettest" SDL3NET.EXE
                          LIBRARIES SDL3 SDL3_NET)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl3nettest/SDL3NET.EXE" DESTINATION TESTS/SDL3NET.EXE
                     DEPENDS sdk-program-sdl3nettest)
    dos64_add_sdk_program(physfstest "${PROJECT_SOURCE_DIR}/tests/sdk/physfstest" PFSTEST.EXE LIBRARIES PHYSFS)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/physfstest/PFSTEST.EXE" DESTINATION TESTS/PFSTEST.EXE
                     DEPENDS sdk-program-physfstest)
    dos64_add_sdk_program(tinygltest "${PROJECT_SOURCE_DIR}/tests/sdk/tinygltest" TGLTEST.EXE LIBRARIES TINYGL)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/tinygltest/TGLTEST.EXE" DESTINATION TESTS/TGLTEST.EXE
                     DEPENDS sdk-program-tinygltest)
    dos64_add_sdk_program(box2dtest "${PROJECT_SOURCE_DIR}/tests/sdk/box2dtest" BOX2D.EXE B2SUITE.EXE LIBRARIES BOX2D)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/box2dtest/BOX2D.EXE" DESTINATION TESTS/BOX2D.EXE
                     DEPENDS sdk-program-box2dtest)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/box2dtest/B2SUITE.EXE" DESTINATION TESTS/B2SUITE.EXE
                     DEPENDS sdk-program-box2dtest)
    dos64_add_sdk_program(nghttp2test "${PROJECT_SOURCE_DIR}/tests/sdk/nghttp2test" NGHTTP2.EXE LIBRARIES LIBNGHTTP2)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/nghttp2test/NGHTTP2.EXE" DESTINATION TESTS/NGHTTP2.EXE
                     DEPENDS sdk-program-nghttp2test)
    dos64_add_sdk_program(curltest "${PROJECT_SOURCE_DIR}/tests/sdk/curltest" CURLTEST.EXE LIBRARIES LIBCURL)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/curltest/CURLTEST.EXE" DESTINATION TESTS/CURLTEST.EXE
                     DEPENDS sdk-program-curltest)
    dos64_add_sdk_program(ssh2test "${PROJECT_SOURCE_DIR}/tests/sdk/ssh2test" SSH2TEST.EXE LIBRARIES LIBSSH2)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/ssh2test/SSH2TEST.EXE" DESTINATION TESTS/SSH2TEST.EXE
                     DEPENDS sdk-program-ssh2test)
    dos64_add_sdk_program(gtesttest "${PROJECT_SOURCE_DIR}/tests/sdk/gtesttest" GTEST.EXE LIBRARIES GOOGLETEST)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/gtesttest/GTEST.EXE" DESTINATION TESTS/GTEST.EXE
                     DEPENDS sdk-program-gtesttest)
    dos64_add_sdk_program(unitytest "${PROJECT_SOURCE_DIR}/tests/sdk/unitytest" UNITYT.EXE UNITYF.EXE LIBRARIES UNITY)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/unitytest/UNITYT.EXE" DESTINATION TESTS/UNITYT.EXE
                     DEPENDS sdk-program-unitytest)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/unitytest/UNITYF.EXE" DESTINATION TESTS/UNITYF.EXE
                     DEPENDS sdk-program-unitytest)
    dos64_add_sdk_program(chipmunktest "${PROJECT_SOURCE_DIR}/tests/sdk/chipmunktest" CHIPMUNK.EXE
                          LIBRARIES CHIPMUNK2D)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/chipmunktest/CHIPMUNK.EXE" DESTINATION TESTS/CHIPMUNK.EXE
                     DEPENDS sdk-program-chipmunktest)
    dos64_add_sdk_program(sdl3ttftest "${PROJECT_SOURCE_DIR}/tests/sdk/sdl3ttftest" SDL3TTF.EXE
                          LIBRARIES SDL3 SDL3_TTF)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl3ttftest/SDL3TTF.EXE" DESTINATION TESTS/SDL3TTF.EXE
                     DEPENDS sdk-program-sdl3ttftest)
    dos64_add_sdk_program(sdl3mixertest "${PROJECT_SOURCE_DIR}/tests/sdk/sdl3mixertest" SDL3MIX.EXE
                          LIBRARIES SDL3 SDL3_MIXER)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl3mixertest/SDL3MIX.EXE" DESTINATION TESTS/SDL3MIX.EXE
                     DEPENDS sdk-program-sdl3mixertest)
    dos64_add_sdk_program(sdl3test "${PROJECT_SOURCE_DIR}/tests/sdk/sdl3test" SDL3TEST.EXE LIBRARIES SDL3)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl3test/SDL3TEST.EXE" DESTINATION TESTS/SDL3TEST.EXE
                     DEPENDS sdk-program-sdl3test)
    dos64_add_sdk_program(sdl3demo "${PROJECT_SOURCE_DIR}/sdk/libraries/sdl3/sample" SDL3DEMO.EXE LIBRARIES SDL3)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/sdl3demo/SDL3DEMO.EXE" DESTINATION TESTS/SDL3DEMO.EXE
                     DEPENDS sdk-program-sdl3demo)
    dos64_add_sdk_program(mztest "${PROJECT_SOURCE_DIR}/tests/sdk/mztest" MZTEST.EXE LIBRARIES MINIZIP)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/mztest/MZTEST.EXE" DESTINATION TESTS/MZTEST.EXE
                     DEPENDS sdk-program-mztest)

    dos64_add_sdk_program(threads "${PROJECT_SOURCE_DIR}/tests/sdk/threads" THREADS.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/threads/THREADS.EXE" DESTINATION TESTS/THREADS.EXE
                     DEPENDS sdk-program-threads)
    dos64_add_sdk_program(pipes "${PROJECT_SOURCE_DIR}/tests/sdk/pipes" PIPES.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/pipes/PIPES.EXE" DESTINATION TESTS/PIPES.EXE
                     DEPENDS sdk-program-pipes)
    dos64_add_sdk_program(uvtest "${PROJECT_SOURCE_DIR}/tests/sdk/libuv" UVTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/uvtest/UVTEST.EXE" DESTINATION TESTS/UVTEST.EXE
                     DEPENDS sdk-program-uvtest)
    dos64_add_sdk_program(vdmlibs "${PROJECT_SOURCE_DIR}/tests/sdk/vdmlibs" VDMLIBS.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/vdmlibs/VDMLIBS.EXE" DESTINATION TESTS/VDMLIBS.EXE
                     DEPENDS sdk-program-vdmlibs)
    dos64_add_sdk_program(tuidemo "${PROJECT_SOURCE_DIR}/tests/sdk/tuidemo" TUIDEMO.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/tuidemo/TUIDEMO.EXE" DESTINATION TESTS/TUIDEMO.EXE
                     DEPENDS sdk-program-tuidemo)
    dos64_add_sdk_program(tuisample "${PROJECT_SOURCE_DIR}/tests/sdk/tuisample" TUISAMPL.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/tuisample/TUISAMPL.EXE" DESTINATION TESTS/TUISAMPL.EXE
                     DEPENDS sdk-program-tuisample)
    dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/tests/sdk/tuisample/TODO.TXT" DESTINATION TESTS/TODO.TXT)
    dos64_add_sdk_program(mousetst "${PROJECT_SOURCE_DIR}/tests/sdk/mousetst" MOUSETST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/mousetst/MOUSETST.EXE" DESTINATION TESTS/MOUSETST.EXE
                     DEPENDS sdk-program-mousetst)
    # DEBUG's call stack and expressions are tried on them, built with debugging information (D379).
    dos64_add_sdk_program(dbgexpr "${PROJECT_SOURCE_DIR}/tests/sdk/dbgexpr" DBGEXPR.EXE DBGEXPRX.EXE
                          CMAKE_ARGS -DCMAKE_BUILD_TYPE=Debug)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/dbgexpr/DBGEXPR.EXE" DESTINATION TESTS/DBGEXPR.EXE
                     DEPENDS sdk-program-dbgexpr)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/dbgexpr/DBGEXPRX.EXE" DESTINATION TESTS/DBGEXPRX.EXE
                     DEPENDS sdk-program-dbgexpr)
    # M29's exit scenario: a C and a C++ program with a DLL, with DWARF, and again with PDB files. Their sources go
    # beside them, where DEBUG finds the lines it shows.
    set(dbgexit_files EXITC.EXE EXITCXX.EXE EXITDLL.DLL EXITCP.EXE EXITCXXP.EXE EXITDLLP.DLL EXITCP.PDB EXITCXXP.PDB
                      EXITDLLP.PDB)
    dos64_add_sdk_program(dbgexit "${PROJECT_SOURCE_DIR}/tests/sdk/dbgexit" ${dbgexit_files} NO_DEBUG)

    foreach(file IN LISTS dbgexit_files)
        dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/dbgexit/${file}" DESTINATION TESTS/${file}
                         DEPENDS sdk-program-dbgexit)
    endforeach()

    foreach(source exitc.c exitcxx.cpp exitdll.c)
        string(TOUPPER ${source} name)
        dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/tests/sdk/dbgexit/${source}" DESTINATION TESTS/${name})
    endforeach()
    dos64_add_sdk_program(pentest "${PROJECT_SOURCE_DIR}/tests/sdk/pentest" PENTEST.EXE)
    dos64_stage_file(FILE "${CMAKE_BINARY_DIR}/sdk/programs/pentest/PENTEST.EXE" DESTINATION TESTS/PENTEST.EXE
                     DEPENDS sdk-program-pentest)
endif()

# A text with tabs, for the M23 scenario's network printer, which expands them in text mode (D266).
dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/TABS.TXT" DESTINATION TESTS/TABS.TXT)