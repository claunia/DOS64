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
# DOS64's manuals (D273). STYLE.pdf is how they are written, and the specimen of their look; SDK.pdf the SDK's book,
# its programmer's guide and the reference of <dos64.h>; CLIB.pdf the DOS64 C Library Reference; CPPLIB.pdf the
# DOS64 C++ Library Reference; DDK.pdf the DDK's book, its guide to drivers and the reference of <dos64/driver.h>;
# RBASIC.pdf the guide and the language reference of Claunia's Rapid BASIC (D334); DEBUG.pdf the book "Debugging in
# DOS64", on building programs with debugging information and debugging them with DEBUG (D379); SAPPHIRE.pdf the
# DOS64 Sapphire User's Guide, the book of tasks on Sapphire, MAXVIEW, the accessories and the Control Panel; SAPDEV.pdf
# the DOS64 Sapphire Developer's Guide and Reference, on writing Sapphire programs, with the reference of the bindings.
# All but STYLE.pdf go in \DOS64\DOCS, for the DOCS package. PAINT.pdf is the Sapphire Paint User's Guide, the book
# of the additional paint program: its sources live beside the program's in apps/paint, and it goes in \APPS\PAINT
# with the PAINT package, not in the base system's. WRITE.pdf is the Sapphire Write User's Guide, the additional
# word processor's book, staged to \APPS\WRITE with the WRITE package the same way.

dos64_add_manual(style SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/style/STYLE.adoc" OUTPUT STYLE.pdf)

file(GLOB sdk_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/sdk/*.adoc")
dos64_add_manual(sdk SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/sdk/SDK.adoc" OUTPUT SDK.pdf PACKAGE DEPENDS ${sdk_chapters})

file(GLOB clib_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/clib/*.adoc")
dos64_add_manual(clib SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/clib/CLIB.adoc" OUTPUT CLIB.pdf PACKAGE
                 DEPENDS ${clib_chapters})

file(GLOB cpplib_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cpplib/*.adoc")
dos64_add_manual(cpplib SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/cpplib/CPPLIB.adoc" OUTPUT CPPLIB.pdf PACKAGE
                 DEPENDS ${cpplib_chapters})

file(GLOB ddk_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ddk/*.adoc")
dos64_add_manual(ddk SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/ddk/DDK.adoc" OUTPUT DDK.pdf PACKAGE DEPENDS ${ddk_chapters})

file(GLOB tui_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tui/*.adoc"
     "${CMAKE_CURRENT_SOURCE_DIR}/tui/images/*.png")
set(tui_sample "${PROJECT_SOURCE_DIR}/tests/sdk/tuisample")
dos64_add_manual(tui SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/tui/TUI.adoc" OUTPUT TUI.pdf PACKAGE
                 DEPENDS ${tui_chapters} "${tui_sample}/tuisample.c" "${tui_sample}/CMakeLists.txt")

file(GLOB guide_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/guide/*.adoc"
     "${CMAKE_CURRENT_SOURCE_DIR}/guide/images/*.png")
dos64_add_manual(guide SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/guide/GUIDE.adoc" OUTPUT GUIDE.pdf PACKAGE
                 DEPENDS ${guide_chapters})

file(GLOB rbasic_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/rbasic/*.adoc"
     "${CMAKE_CURRENT_SOURCE_DIR}/rbasic/images/*.png")
dos64_add_manual(rbasic SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/rbasic/RBASIC.adoc" OUTPUT RBASIC.pdf PACKAGE
                 DEPENDS ${rbasic_chapters})

file(GLOB debug_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/debug/*.adoc"
     "${CMAKE_CURRENT_SOURCE_DIR}/debug/images/*.png")
dos64_add_manual(debug SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/debug/DEBUG.adoc" OUTPUT DEBUG.pdf PACKAGE
                 DEPENDS ${debug_chapters})

file(GLOB sapphire_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/sapphire/*.adoc"
     "${CMAKE_CURRENT_SOURCE_DIR}/sapphire/images/*.png")
dos64_add_manual(sapphire SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/sapphire/SAPPHIRE.adoc" OUTPUT SAPPHIRE.pdf PACKAGE
                 DEPENDS ${sapphire_chapters})

file(GLOB sapdev_chapters CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/sapdev/*.adoc"
     "${CMAKE_CURRENT_SOURCE_DIR}/sapdev/images/*.png")
set(sap_sample "${PROJECT_SOURCE_DIR}/sdk/samples/sapsampl")
dos64_add_manual(sapdev SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/sapdev/SAPDEV.adoc" OUTPUT SAPDEV.pdf PACKAGE
                 DEPENDS ${sapdev_chapters} "${sap_sample}/sapsampl.c" "${sap_sample}/sapsampl.srs"
                         "${sap_sample}/CMakeLists.txt")

# Sapphire Paint's book, whose sources live beside the program's (D471).
file(GLOB paint_chapters CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/apps/paint/*.adoc"
     "${PROJECT_SOURCE_DIR}/apps/paint/images/*.png")
dos64_add_manual(paint SOURCE "${PROJECT_SOURCE_DIR}/apps/paint/PAINT.adoc" OUTPUT PAINT.pdf PACKAGE
                 DESTINATION APPS/PAINT DEPENDS ${paint_chapters})

# Sapphire Write's book, whose sources live beside the program's (D521).
file(GLOB write_chapters CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/apps/write/*.adoc"
     "${PROJECT_SOURCE_DIR}/apps/write/images/*.png")
dos64_add_manual(write SOURCE "${PROJECT_SOURCE_DIR}/apps/write/WRITE.adoc" OUTPUT WRITE.pdf PACKAGE
                 DESTINATION APPS/WRITE DEPENDS ${write_chapters})

dos64_add_manuals_target()