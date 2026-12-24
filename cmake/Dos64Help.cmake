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
# HELP.HLP, the help HELP shows (D193), made by tools/help/mkhelp.py from apps/help/topics. Its topics must cover every
# program, driver and data file staged in \DOS64, COMMAND.COM, the VDM, every internal command and every CONFIG.SYS
# directive, or the build fails: a program added needs its help topic.
#
#   dos64_add_help_file()   after every directory has staged its files

function(dos64_add_help_file)
    get_property(staged GLOBAL PROPERTY DOS64_STAGED_FILES)

    set(required COMMAND VDM)

    foreach(file IN LISTS staged)
        if(file MATCHES "/DOS64/([^/]+)\\.(EXE|COM)$")
            list(APPEND required "${CMAKE_MATCH_1}")
        elseif(file MATCHES "/DOS64/([^/]+\\.(SYS|IFS))$")
            list(APPEND required "${CMAKE_MATCH_1}")
        endif()
    endforeach()

    list(REMOVE_DUPLICATES required)
    list(JOIN required "\n" text)

    set(list "${CMAKE_BINARY_DIR}/help/required.txt")
    set(output "${CMAKE_BINARY_DIR}/help/HELP.HLP")
    set(topics "${PROJECT_SOURCE_DIR}/apps/help/topics")

    file(WRITE "${list}.new" "${text}\n")
    file(COPY_FILE "${list}.new" "${list}" ONLY_IF_DIFFERENT)

    file(GLOB topic_files CONFIGURE_DEPENDS "${topics}/*.txt")

    add_custom_command(OUTPUT "${output}"
        COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/help/mkhelp.py" --topics "${topics}"
                --usage "${PROJECT_SOURCE_DIR}/apps/command/usage.c"
                --config "${PROJECT_SOURCE_DIR}/kernel/src/core/config.c" --required "${list}" --output "${output}"
        DEPENDS "${PROJECT_SOURCE_DIR}/tools/help/mkhelp.py" "${PROJECT_SOURCE_DIR}/apps/command/usage.c"
                "${PROJECT_SOURCE_DIR}/kernel/src/core/config.c" "${list}" ${topic_files}
        COMMENT "Making HELP.HLP"
        VERBATIM)
    add_custom_target(dos64_help_file DEPENDS "${output}")

    dos64_stage_file(FILE "${output}" DESTINATION DOS64/HELP.HLP DEPENDS dos64_help_file)
endfunction()