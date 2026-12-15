# SPDX-License-Identifier: GPL-3.0-or-later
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