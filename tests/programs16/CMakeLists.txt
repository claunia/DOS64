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
#
# The 16-bit runtime test programs: .COM files for the VDM, assembled by the LLVM toolchain (Clang's integrated
# assembler with .code16, then ld.lld to a flat binary at offset 100h), and put in \TESTS on the images.

find_program(DOS64_LD_LLD NAMES ld.lld REQUIRED)

# Builds <name>.COM from <name>.S.
function(dos64_add_com name)
    string(TOUPPER ${name} upper)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/${name}.S")
    set(object "${CMAKE_CURRENT_BINARY_DIR}/${name}.o")
    set(program "${CMAKE_CURRENT_BINARY_DIR}/${upper}.COM")

    add_custom_command(OUTPUT "${program}"
        COMMAND "${DOS64_CLANG}" --target=i386-unknown-none-elf -c "${source}" -o "${object}"
        COMMAND "${DOS64_LD_LLD}" -m elf_i386 --image-base=0 -Ttext=0x100 -e _start --oformat=binary "${object}"
                -o "${program}"
        DEPENDS "${source}"
        COMMENT "Assembling ${upper}.COM"
        VERBATIM)
    add_custom_target(${name}_com DEPENDS "${program}")
    dos64_stage_file(FILE "${program}" DESTINATION TESTS/${upper}.COM DEPENDS ${name}_com)
endfunction()

dos64_add_com(dpmi16)
dos64_add_com(dpmi32)
dos64_add_com(dpmi10)
dos64_add_com(dpminest)
dos64_add_com(dpmidos)
dos64_add_com(pkttest)
dos64_add_com(ne2ktest)
dos64_add_com(dosver)
dos64_add_com(netprint)
dos64_add_com(sharedos)
dos64_add_com(commit16)
dos64_add_com(cdaudio)
dos64_add_com(flopswap)
dos64_add_com(mouse7d)
dos64_add_com(joyport)
dos64_add_com(dirlist)
dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/NE2KTEST.VDM" DESTINATION TESTS/NE2KTEST.VDM)