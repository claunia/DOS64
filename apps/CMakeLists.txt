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
# Shell and utilities.

# The programs that come with DOS64, built with the SDK and put in \DOS64.
if(DOS64_BUILD_SDK)
    foreach(program access alarm append assign attrib bluetooth chkdsk choice configure debug defrag deltree devload
                    dpms edit edlin eject emm386 exe2bin fc fdisk fep filelink find format ftp help himem installhw
                    ipconfig iphone join joystick keyb label lock login mem mirror mixer mode more net nlsfunc
                    ntp password ping pkg pmset power print qemuga replace rexx rsc2png sapphire scandisk scheduler server
                    setup setver smartdrv sort subst sys sysinfo telnet undelete unformat xcopy xdf xdfcopy)
        string(TOUPPER ${program} name)
        dos64_add_sdk_program(${program} "${CMAKE_CURRENT_SOURCE_DIR}/${program}" ${name}.EXE)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/${program}/${name}.EXE" DESTINATION DOS64/${name}.EXE
                         DEPENDS sdk-program-${program})
    endforeach()

    # MAXVIEW, the Desktop: MAXVIEW.APP, a Sapphire program in \DOS64\SAPPHIRE (D343), and MAXVIEW.EXE, the
    # console-subsystem stub in \DOS64 that starts SAPPHIRE with it. Its resources (maxview.srs) are compiled by
    # the host's SRSC, so it depends on the host tools.
    dos64_add_sdk_program(maxview "${CMAKE_CURRENT_SOURCE_DIR}/maxview" MAXVIEW.APP MAXVIEW.EXE
                          CMAKE_ARGS "-DDOS64_SRSC=${DOS64_SRSC}" DEPENDS dos64_host_tools)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/maxview/MAXVIEW.APP" DESTINATION DOS64/SAPPHIRE/MAXVIEW.APP
                     DEPENDS sdk-program-maxview)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/maxview/MAXVIEW.EXE" DESTINATION DOS64/MAXVIEW.EXE
                     DEPENDS sdk-program-maxview)

    # CPANEL, the control panel: CPANEL.APP, a Sapphire program in \DOS64\SAPPHIRE (D409). Its resources
    # (cpanel.srs) are compiled by the host's SRSC, so it depends on the host tools.
    dos64_add_sdk_program(cpanel "${CMAKE_CURRENT_SOURCE_DIR}/cpanel" CPANEL.APP
                          CMAKE_ARGS "-DDOS64_SRSC=${DOS64_SRSC}" DEPENDS dos64_host_tools)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/cpanel/CPANEL.APP" DESTINATION DOS64/SAPPHIRE/CPANEL.APP
                     DEPENDS sdk-program-cpanel)

    # PAINT, Sapphire Paint: PAINT.APP, a Sapphire program in \APPS\PAINT, an additional program with its own
    # package (D247), not in the base system. Its resources (paint.srs) are compiled by the host's SRSC, so it
    # depends on the host tools.
    dos64_add_sdk_program(paint "${CMAKE_CURRENT_SOURCE_DIR}/paint" PAINT.APP
                          CMAKE_ARGS "-DDOS64_SRSC=${DOS64_SRSC}" DEPENDS dos64_host_tools)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/paint/PAINT.APP" DESTINATION APPS/PAINT/PAINT.APP
                     DEPENDS sdk-program-paint)

    # WRITE, Sapphire Write: WRITE.APP, a Sapphire program in \APPS\WRITE, an additional program with its
    # own package (D247), not in the base system, after PAINT's pattern. Its resources (write.srs) are
    # compiled by the host's SRSC, so it depends on the host tools.
    dos64_add_sdk_program(write "${CMAKE_CURRENT_SOURCE_DIR}/write" WRITE.APP
                          CMAKE_ARGS "-DDOS64_SRSC=${DOS64_SRSC}" DEPENDS dos64_host_tools)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/write/WRITE.APP" DESTINATION APPS/WRITE/WRITE.APP
                     DEPENDS sdk-program-write)

    # TUTORIAL.SWD, the tutorial the program ships beside itself, dogfooding the .SWD format (D522):
    # generated on the host by apps/write/tutorgen.c from the program's own format code, committed
    # beside its generator.
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/write/TUTORIAL.SWD" DESTINATION APPS/WRITE/TUTORIAL.SWD)

    # BACKUP and RESTORE, which share the backup files' format, from one directory (D180).
    dos64_add_sdk_program(backup "${CMAKE_CURRENT_SOURCE_DIR}/backup" BACKUP.EXE RESTORE.EXE)

    foreach(name BACKUP RESTORE)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/backup/${name}.EXE" DESTINATION DOS64/${name}.EXE
                         DEPENDS sdk-program-backup)
    endforeach()

    # Claunia's Rapid BASIC, QBASIC.COM, which runs it (D318, D328), and RBRT.OVL, the runtime its compiled programs are
    # made of, beside it in \DOS64\RBASIC (D331).
    dos64_add_sdk_program(rbasic "${CMAKE_CURRENT_SOURCE_DIR}/rbasic" RBASIC.EXE QBASIC.COM RBRT.OVL)

    foreach(name RBASIC.EXE QBASIC.COM)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/rbasic/${name}" DESTINATION DOS64/${name}
                         DEPENDS sdk-program-rbasic)
    endforeach()

    # TANKS.BAS, RBASIC's example program, beside it as QBasic's examples were beside QBASIC (D335).
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/rbasic/examples/TANKS.BAS" DESTINATION DOS64/TANKS.BAS)
    # RBASIC's help on its language, beside it, from the reference's one source (D333).
    find_program(DOS64_PYTHON NAMES python3 REQUIRED)
    set(rbasic_ref "${CMAKE_CURRENT_SOURCE_DIR}/rbasic")
    set(rbasic_help "${CMAKE_CURRENT_BINARY_DIR}/rbasic/RBASIC.HLP")
    file(GLOB rbasic_topics CONFIGURE_DEPENDS "${rbasic_ref}/ref/*.txt")
    add_custom_command(OUTPUT "${rbasic_help}"
        COMMAND "${DOS64_PYTHON}" -I "${PROJECT_SOURCE_DIR}/tools/rbasic/mkrbhelp.py" --help-file "${rbasic_help}"
        DEPENDS "${PROJECT_SOURCE_DIR}/tools/rbasic/mkrbhelp.py" ${rbasic_topics} "${rbasic_ref}/front/keywords.h"
                "${rbasic_ref}/common/errors.h" "${rbasic_ref}/common/errors.c"
        COMMENT "Making RBASIC.HLP"
        VERBATIM)
    add_custom_target(rbasic_help_file DEPENDS "${rbasic_help}")
    dos64_stage_file(FILE "${rbasic_help}" DESTINATION DOS64/RBASIC.HLP DEPENDS rbasic_help_file)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/rbasic/RBRT.OVL" DESTINATION DOS64/RBASIC/RBRT.OVL
                     DEPENDS sdk-program-rbasic)

    # SQLite's shell, an additional program in \APPS\BIN with its own package (D247), linked with the SDK's SQLite.
    dos64_add_sdk_program(sqlite "${CMAKE_CURRENT_SOURCE_DIR}/sqlite" SQLITE3.EXE LIBRARIES LIBSQLITE)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/sqlite/SQLITE3.EXE" DESTINATION APPS/BIN/SQLITE3.EXE
                     DEPENDS sdk-program-sqlite)

    # curl, an additional program in \APPS\BIN with its own package (D247, D590). Its manual is in \APPS\CURL.
    dos64_add_sdk_program(curl "${CMAKE_CURRENT_SOURCE_DIR}/curl" CURL.EXE CURL.TXT LIBRARIES LIBNGHTTP2 BROTLI)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/curl/CURL.EXE" DESTINATION APPS/BIN/CURL.EXE
                     DEPENDS sdk-program-curl)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/curl/CURL.TXT"
                     DESTINATION APPS/CURL/CURL.TXT DEPENDS sdk-program-curl)

    # XZ Utils' programs, additional ones in \APPS\BIN with their own package (D247, D566), also as the names upstream
    # links to xz, which it tells apart by (D256). Their manual pages are in \APPS\XZ.
    dos64_add_sdk_program(xz "${CMAKE_CURRENT_SOURCE_DIR}/xz" XZ.EXE XZDEC.EXE LZMADEC.EXE LZMAINFO.EXE)

    foreach(name XZ UNXZ XZCAT LZMA UNLZMA LZCAT)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/xz/XZ.EXE" DESTINATION APPS/BIN/${name}.EXE
                         DEPENDS sdk-program-xz)
    endforeach()

    foreach(name XZDEC LZMADEC LZMAINFO)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/xz/${name}.EXE" DESTINATION APPS/BIN/${name}.EXE
                         DEPENDS sdk-program-xz)
    endforeach()

    foreach(page xz/xz.1 xzdec/xzdec.1 lzmainfo/lzmainfo.1)
        get_filename_component(name "${page}" NAME)
        dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/xz/src/${page}" DESTINATION APPS/XZ/${name})
    endforeach()

    # FLAC's programs, additional ones in \APPS\BIN with their own package (D247, D569). Their manuals are in
    # \APPS\FLAC.
    dos64_add_sdk_program(flac "${CMAKE_CURRENT_SOURCE_DIR}/flac" FLAC.EXE METAFLAC.EXE LIBRARIES LIBOGG)

    foreach(name FLAC METAFLAC)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/flac/${name}.EXE" DESTINATION APPS/BIN/${name}.EXE
                         DEPENDS sdk-program-flac)
    endforeach()

    foreach(page flac metaflac)
        string(TOUPPER "${page}" name)
        dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/flac/man/${page}.md" DESTINATION APPS/FLAC/${name}.MD)
    endforeach()

    # bzip2, also as BUNZIP2 and BZCAT, which it tells apart by its name, as on Unix where they are its links.
    dos64_add_sdk_program(bzip2 "${CMAKE_CURRENT_SOURCE_DIR}/bzip2" BZIP2.EXE)

    foreach(name BZIP2 BUNZIP2 BZCAT)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/bzip2/BZIP2.EXE" DESTINATION DOS64/${name}.EXE
                         DEPENDS sdk-program-bzip2)
    endforeach()

    # zstd, also as UNZSTD and ZSTDCAT, which it tells apart by its name (D256).
    dos64_add_sdk_program(zstd "${CMAKE_CURRENT_SOURCE_DIR}/zstd" ZSTD.EXE)

    foreach(name ZSTD UNZSTD ZSTDCAT)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/zstd/ZSTD.EXE" DESTINATION DOS64/${name}.EXE
                         DEPENDS sdk-program-zstd)
    endforeach()

    # lzip (D256).
    dos64_add_sdk_program(lzip "${CMAKE_CURRENT_SOURCE_DIR}/lzip" LZIP.EXE)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/lzip/LZIP.EXE" DESTINATION DOS64/LZIP.EXE DEPENDS sdk-program-lzip)

    # md5deep and hashdeep, as MD5DEEP and its copies SHA1DEEP, SHA256DEEP and XXHDEEP, which tell their algorithm by
    # their name (D258).
    dos64_add_sdk_program(hashdeep "${CMAKE_CURRENT_SOURCE_DIR}/hashdeep" MD5DEEP.EXE)

    foreach(name MD5DEEP SHA1DEEP SHA256DEEP XXHDEEP)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/hashdeep/MD5DEEP.EXE" DESTINATION DOS64/${name}.EXE
                         DEPENDS sdk-program-hashdeep)
    endforeach()

    # GNU Wget (D256).
    dos64_add_sdk_program(wget "${CMAKE_CURRENT_SOURCE_DIR}/wget" WGET.EXE)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/wget/WGET.EXE" DESTINATION DOS64/WGET.EXE DEPENDS sdk-program-wget)

    # GNU gzip, also as GUNZIP and ZCAT, which it tells apart by its name (D256).
    dos64_add_sdk_program(gzip "${CMAKE_CURRENT_SOURCE_DIR}/gzip" GZIP.EXE)

    foreach(name GZIP GUNZIP ZCAT)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/gzip/GZIP.EXE" DESTINATION DOS64/${name}.EXE
                         DEPENDS sdk-program-gzip)
    endforeach()

    # DISKCOPY and DISKCOMP, which share the diskettes and disk images, from one directory (D184).
    dos64_add_sdk_program(diskcopy "${CMAKE_CURRENT_SOURCE_DIR}/diskcopy" DISKCOPY.EXE DISKCOMP.EXE)

    foreach(name DISKCOPY DISKCOMP)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/diskcopy/${name}.EXE" DESTINATION DOS64/${name}.EXE
                         DEPENDS sdk-program-diskcopy)
    endforeach()

    # EDIT's syntax definitions, in the SYNTAX directory beside it.
    file(GLOB syntax_definitions CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/edit/syntax/*.SYN")

    foreach(definition ${syntax_definitions})
        get_filename_component(name "${definition}" NAME)
        dos64_stage_file(FILE "${definition}" DESTINATION DOS64/SYNTAX/${name})
    endforeach()

    # DEBUG's 16-bit mode: FreeDOS DEBUG, in its DEBUGX build that also debugs DPMI programs, which DEBUG runs in the
    # VDM (D096). Its manual and its license go beside it.
    set(freedos_debug "${PROJECT_SOURCE_DIR}/third_party/freedos-debug")
    dos64_stage_file(FILE "${freedos_debug}/BIN/DEBUGX.COM" DESTINATION DOS64/VDM/DEBUG16.COM)
    dos64_stage_file(FILE "${freedos_debug}/DOC/DEBUG/DEBUG.TXT" DESTINATION DOS64/VDM/DEBUG16.TXT)
    dos64_stage_file(FILE "${freedos_debug}/LICENSE.TXT" DESTINATION DOS64/VDM/DEBUGLIC.TXT)

    # Regina REXX's manual, of the REXX language and Regina's functions, for REXX. RegUtil's, a library DOS64's REXX is
    # not built with, is left out.
    dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/regina/doc/regina.pdf"
                     DESTINATION DOS64/DOCS/REXX/REGINA.PDF)

    # FEP's input method dictionaries, beside it.
    include("${CMAKE_CURRENT_SOURCE_DIR}/fep/dictionaries.cmake")

    foreach(name FEPJA FEPKO FEPZH)
        dos64_stage_file(FILE "${DOS64_IME_DIR}/${name}.DIC" DESTINATION DOS64/${name}.DIC
                         DEPENDS dos64_ime_dictionaries)
    endforeach()

    # SYSINFO's PCI and USB names, made from the pciids and usbids databases.
    find_program(DOS64_PYTHON NAMES python3 REQUIRED)
    set(sysinfo_ids "${CMAKE_CURRENT_BINARY_DIR}/sysinfo/SYSINFO.IDS")
    add_custom_command(OUTPUT "${sysinfo_ids}"
        COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/ids/mkids.py"
                --pci "${PROJECT_SOURCE_DIR}/third_party/pciids/pci.ids"
                --usb "${PROJECT_SOURCE_DIR}/third_party/usbids/usb.ids" --output "${sysinfo_ids}"
        DEPENDS "${PROJECT_SOURCE_DIR}/tools/ids/mkids.py" "${PROJECT_SOURCE_DIR}/third_party/pciids/pci.ids"
                "${PROJECT_SOURCE_DIR}/third_party/usbids/usb.ids"
        COMMENT "Making SYSINFO.IDS"
        VERBATIM)
    add_custom_target(dos64_sysinfo_ids DEPENDS "${sysinfo_ids}")
    dos64_stage_file(FILE "${sysinfo_ids}" DESTINATION DOS64/SYSINFO.IDS DEPENDS dos64_sysinfo_ids)

    # NTP's settings, with the time servers it asks (D254).
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/ntp/NTP.INI" DESTINATION DOS64/NTP.INI)

    # ScanDisk's settings, beside it.
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/scandisk/SCANDISK.INI" DESTINATION DOS64/SCANDISK.INI)

    # SAPPHIRE.INI, the host's settings: the directory Sapphire's programs and accessories are in (D343).
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/sapphire/SAPPHIRE.INI" DESTINATION DOS64/SAPPHIRE.INI)

    # The default TrueType font, Atascii Basic (SIL OFL 1.1, D269): a file of its own in \DOS64\SAPPHIRE\FONTS (D444),
    # read at run time, never built into SAPPHIRE.EXE or a program.
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Atascii-Basic.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/ATASCIIC.TTF)

    # The outline equivalents of GEM's Swiss and Dutch (SIL OFL 1.1, D269), chosen in the side-by-side
    # comparison in third_party/fonts/CANDIDATES.md: files of their own in \DOS64\SAPPHIRE\FONTS (D444), read at run
    # time, never built into SAPPHIRE.EXE or a program. Arimo is the Swiss (sans) family, Tinos the
    # Dutch (serif) family.
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Arimo-Regular.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/ARIMO.TTF)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Arimo-Bold.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/ARIMOB.TTF)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Arimo-Italic.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/ARIMOI.TTF)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Arimo-BoldItalic.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/ARIMBI.TTF)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Tinos-Regular.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/TINOS.TTF)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Tinos-Bold.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/TINOSB.TTF)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Tinos-Italic.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/TINOSI.TTF)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fonts/Tinos-BoldItalic.ttf"
                     DESTINATION DOS64/SAPPHIRE/FONTS/TINOSBI.TTF)

    # GEM's own bitmap fonts (GPL-2.0+, from OpenGEM Release 7, D269): the system fonts and GDOS's Swiss
    # and Dutch in their sizes, converted by gemfonts from third_party/gem-fonts to Sapphire's .SBF
    # format — files of their own in \DOS64\SAPPHIRE\FONTS (D444), read at run time, never built into SAPPHIRE.EXE or
    # a program. Where the release carries two variants of a size, the GV one is staged, the variant the
    # side-by-side comparison in third_party/fonts/CANDIDATES.md used; 7 and 18 pt exist only as GVP.
    set(gem_fonts_dir "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/gem-fonts")
    foreach(gem_font "AA070GVP.VGA:SWISS07.SBF" "AA0100GV.VGA:SWISS10.SBF" "AA0140GV.VGA:SWISS14.SBF"
                     "AA180GVP.VGA:SWISS18.SBF" "AA0200GV.VGA:SWISS20.SBF" "AA0280GV.VGA:SWISS28.SBF"
                     "AA0360GV.VGA:SWISS36.SBF" "AA0480GV.VGA:SWISS48.SBF"
                     "AI070GVP.VGA:DUTCH07.SBF" "AI0100GV.VGA:DUTCH10.SBF" "AI0140GV.VGA:DUTCH14.SBF"
                     "AI180GVP.VGA:DUTCH18.SBF" "AI0200GV.VGA:DUTCH20.SBF" "AI0280GV.VGA:DUTCH28.SBF"
                     "AI0360GV.VGA:DUTCH36.SBF" "AI0480GV.VGA:DUTCH48.SBF"
                     "STANDARD.PSF:STANDARD.SBF" "VIEWMAX.PSF:VIEWMAX.SBF" "ROMAN.PSF:ROMAN.SBF"
                     "SANSERIF.PSF:SANSERIF.SBF" "MODERN.PSF:MODERN.SBF")
        string(REPLACE ":" ";" gem_pair "${gem_font}")
        list(GET gem_pair 0 gem_src)
        list(GET gem_pair 1 gem_dst)
        set(gem_sbf "${CMAKE_CURRENT_BINARY_DIR}/gem-fonts/${gem_dst}")
        add_custom_command(OUTPUT "${gem_sbf}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/gem-fonts"
            COMMAND "${DOS64_GEMFONTS}" "${gem_fonts_dir}/${gem_src}" "${gem_sbf}"
            DEPENDS dos64_host_tools "${gem_fonts_dir}/${gem_src}"
            COMMENT "Converting GEM's ${gem_src} to ${gem_dst}"
            VERBATIM)
        dos64_stage_file(FILE "${gem_sbf}" DESTINATION DOS64/SAPPHIRE/FONTS/${gem_dst} DEPENDS dos64_host_tools)
    endforeach()

    # 72 points, which GEM has no file for, are the 36 point fonts at twice their size, as GEM's VDI doubled a
    # font for a size it lacked (D464).
    foreach(gem_font "AA0360GV.VGA:SWISS72.SBF" "AI0360GV.VGA:DUTCH72.SBF")
        string(REPLACE ":" ";" gem_pair "${gem_font}")
        list(GET gem_pair 0 gem_src)
        list(GET gem_pair 1 gem_dst)
        set(gem_sbf "${CMAKE_CURRENT_BINARY_DIR}/gem-fonts/${gem_dst}")
        add_custom_command(OUTPUT "${gem_sbf}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/gem-fonts"
            COMMAND "${DOS64_GEMFONTS}" --double "${gem_fonts_dir}/${gem_src}" "${gem_sbf}"
            DEPENDS dos64_host_tools "${gem_fonts_dir}/${gem_src}"
            COMMENT "Doubling GEM's ${gem_src} to ${gem_dst}"
            VERBATIM)
        dos64_stage_file(FILE "${gem_sbf}" DESTINATION DOS64/SAPPHIRE/FONTS/${gem_dst} DEPENDS dos64_host_tools)
    endforeach()

    # LOCK's screens, beside it (D240).
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/lock/LOCK.TXT" DESTINATION DOS64/LOCK.TXT)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/lock/LOCK.ERR" DESTINATION DOS64/LOCK.ERR)

    # LOGIN's screens, in the security directory, \DOS64 until LOGIN is given another (D243).
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/login/LOGIN.TXT" DESTINATION DOS64/LOGIN.TXT)
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/login/LOGIN.ERR" DESTINATION DOS64/LOGIN.ERR)

    # ANSI.SYS, the driver that makes the console take ANSI escape sequences (D126).
    dos64_add_sdk_program(ansi "${CMAKE_CURRENT_SOURCE_DIR}/ansi" ANSI.SYS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/ansi/ANSI.SYS" DESTINATION DOS64/ANSI.SYS
                     DEPENDS sdk-program-ansi)

    # RAMDRIVE.SYS, a storage driver (D191), from drivers/ramdrive.
    dos64_add_sdk_program(ramdrive "${PROJECT_SOURCE_DIR}/drivers/ramdrive" RAMDRIVE.SYS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/ramdrive/RAMDRIVE.SYS" DESTINATION DOS64/RAMDRIVE.SYS
                     DEPENDS sdk-program-ramdrive)

    # COMMAND.COM, the shell, in the root of the boot drive, where SHELL= looks by default.
    dos64_add_sdk_program(command "${CMAKE_CURRENT_SOURCE_DIR}/command" COMMAND.COM)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/command/COMMAND.COM" DESTINATION COMMAND.COM
                     DEPENDS sdk-program-command)

    # Sapphire's accessories, .ACC files in \DOS64\SAPPHIRE that SAPPHIRE.EXE loads and offers in every program's
    # menu (D343). They are built like .APP files, with the sapphire PE subsystem (5341h), and COMMAND.COM does not
    # run them.
    foreach(acc calc clock clipdemo)
        string(TOUPPER ${acc} ACC_NAME)
        dos64_add_sdk_program(sapphire-${acc} "${CMAKE_CURRENT_SOURCE_DIR}/sapphire/${acc}" ${ACC_NAME}.ACC)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/sapphire-${acc}/${ACC_NAME}.ACC"
                         DESTINATION DOS64/SAPPHIRE/${ACC_NAME}.ACC
                         DEPENDS sdk-program-sapphire-${acc})
    endforeach()

    # WINDEMO.APP, the demo of several Sapphire programs at once (D253): each instance a coroutine with its
    # own window, started from another through sap_exec().
    dos64_add_sdk_program(sapphire-windemo "${CMAKE_CURRENT_SOURCE_DIR}/sapphire/windemo" WINDEMO.APP)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/sapphire-windemo/WINDEMO.APP"
                     DESTINATION DOS64/SAPPHIRE/WINDEMO.APP
                     DEPENDS sdk-program-sapphire-windemo)
endif()