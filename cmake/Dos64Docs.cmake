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
# DOS64's manuals: AsciiDoc books made into PDF files by asciidoctor-pdf, with DOS64's theme and converter in
# docs/style, in the look of Open Watcom's documentation (D273). Without asciidoctor-pdf on the host, the manuals are
# left out and the build says so.
#
#   dos64_add_manual(<name> SOURCE <file.adoc> OUTPUT <file.pdf> [PACKAGE] [DESTINATION <dir>] [DEPENDS <files>...])
#       makes the PDF in the build's docs directory, at every build that changes its sources or the style; DEPENDS
#       names the files the book includes, as its chapters and pictures; PACKAGE stages it in <dir> — DOS64/DOCS
#       when DESTINATION is not given — in capitals, in the package whose [Paths] hold that directory
#
#   dos64_add_manuals_target()
#       adds the manuals target, which makes them all; call once, after the last dos64_add_manual()

find_program(DOS64_ASCIIDOCTOR_PDF asciidoctor-pdf)

if(NOT DOS64_ASCIIDOCTOR_PDF)
    message(STATUS "asciidoctor-pdf not found: the manuals are not made")
endif()

function(dos64_add_manual name)
    cmake_parse_arguments(MANUAL "PACKAGE" "SOURCE;OUTPUT;DESTINATION" "DEPENDS" ${ARGN})

    if(NOT DOS64_ASCIIDOCTOR_PDF)
        return()
    endif()

    set(style "${PROJECT_SOURCE_DIR}/docs/style")
    set(output "${CMAKE_BINARY_DIR}/docs/${MANUAL_OUTPUT}")

    # The same sources give the same PDF when SOURCE_DATE_EPOCH dates it.
    if(DEFINED ENV{SOURCE_DATE_EPOCH})
        set(environment "SOURCE_DATE_EPOCH=$ENV{SOURCE_DATE_EPOCH}")
    else()
        set(environment "DOS64_MANUAL=${name}")
    endif()

    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E env "${environment}" "${DOS64_ASCIIDOCTOR_PDF}" -r "${style}/dos64-pdf.rb"
                -a pdf-theme=dos64 -a "pdf-themesdir=${style}" -o "${output}" "${MANUAL_SOURCE}"
        DEPENDS "${MANUAL_SOURCE}" "${style}/dos64-pdf.rb" "${style}/dos64-theme.yml"
                "${PROJECT_SOURCE_DIR}/docs/logo/dos64-600.png" ${MANUAL_DEPENDS}
        COMMENT "Making ${MANUAL_OUTPUT}"
        VERBATIM)
    add_custom_target(manual_${name} ALL DEPENDS "${output}")
    set_property(GLOBAL APPEND PROPERTY DOS64_MANUAL_TARGETS manual_${name})

    if(MANUAL_PACKAGE)
        string(TOUPPER "${MANUAL_OUTPUT}" staged)

        if(NOT MANUAL_DESTINATION)
            set(MANUAL_DESTINATION "DOS64/DOCS")
        endif()

        dos64_stage_file(FILE "${output}" DESTINATION "${MANUAL_DESTINATION}/${staged}" DEPENDS manual_${name})
    endif()
endfunction()

function(dos64_add_manuals_target)
    if(NOT DOS64_ASCIIDOCTOR_PDF)
        return()
    endif()

    get_property(manuals GLOBAL PROPERTY DOS64_MANUAL_TARGETS)
    add_custom_target(manuals DEPENDS ${manuals})
endfunction()