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
# Helpers for building DOS64 target images. Included by the top-level CMakeLists.txt in target mode.

include_guard(GLOBAL)

# Restricts a target to general purpose registers. Kernel and driver code must not touch SSE, x87 or AVX state,
# because the kernel does not save it on interrupts or system calls.
function(dos64_target_no_simd target)
    target_compile_options(${target} PRIVATE -mgeneral-regs-only)
endfunction()

# Adds a UEFI application: a PE32+ image with the EFI application subsystem and efi_main as its entry point.
#
#   dos64_add_efi_application(<target> <sources>...)
function(dos64_add_efi_application target)
    add_executable(${target} ${ARGN})
    set_target_properties(${target} PROPERTIES SUFFIX ".efi")
    target_link_options(${target} PRIVATE "LINKER:--subsystem,efi_application" "LINKER:--entry,efi_main")
endfunction()

# Adds a native DOS64 program: a PE32+ console image with base relocations, since every program is moved to where
# there is room, entered at dos64_start. The program must carry the .dos64 header; the crt0 it links provides it.
#
#   dos64_add_program(<target> <sources>...)
function(dos64_add_program target)
    add_executable(${target} ${ARGN})
    set_target_properties(${target} PROPERTIES SUFFIX ".EXE")
    target_link_options(${target} PRIVATE "LINKER:--subsystem,console" "LINKER:--entry,dos64_start"
                        "LINKER:--dynamicbase")
endfunction()

# Virtual address the kernel image is linked at and mapped to.
# A DLL for native programs, with its import library at <binary dir>/<target>.lib. CMake's generic platform has no
# shared libraries, so the DLL is an executable target linked with -shared. Programs link the import library with
# dos64_link_library().
function(dos64_add_library target)
    add_executable(${target} ${ARGN})
    set_target_properties(${target} PROPERTIES SUFFIX ".DLL")
    set(implib "${CMAKE_CURRENT_BINARY_DIR}/${target}.lib")
    target_link_options(${target} PRIVATE -shared "LINKER:--subsystem,console" "LINKER:--entry,dos64_dll_start"
                        "LINKER:--dynamicbase" "LINKER:--out-implib,${implib}")
    set_target_properties(${target} PROPERTIES DOS64_IMPORT_LIBRARY "${implib}")
endfunction()

function(dos64_link_library target library)
    get_target_property(implib ${library} DOS64_IMPORT_LIBRARY)
    # A link option rather than a library: Ninja does not know the DLL's link step makes the import library.
    add_dependencies(${target} ${library})
    target_link_options(${target} PRIVATE "${implib}")
endfunction()

set(DOS64_KERNEL_BASE 0xFFFFFFFF80000000)

# Adds the kernel image: a PE32+ image with the native subsystem, linked at DOS64_KERNEL_BASE, entered at
# kernel_entry, and built without SIMD instructions.
#
#   dos64_add_kernel_image(<target> <sources>...)
function(dos64_add_kernel_image target)
    add_executable(${target} ${ARGN})
    set_target_properties(${target} PROPERTIES OUTPUT_NAME DOS64 SUFFIX ".SYS")
    target_link_options(${target} PRIVATE "LINKER:--subsystem,native" "LINKER:--entry,kernel_entry"
                        "LINKER:--image-base,${DOS64_KERNEL_BASE}")
    dos64_target_no_simd(${target})
endfunction()