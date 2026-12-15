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
# Kernel, installed as \DOS64.SYS.

enable_language(ASM)

dos64_add_kernel_image(kernel
    src/acpi/acpi.c
    src/arch/apic.c
    src/arch/gdt.c
    src/arch/idt.c
    src/arch/irq.c
    src/arch/isr.S
    src/arch/pic.c
    src/core/entry.c
    src/core/log.c
    src/core/monitor.c
    src/core/panic.c
    src/core/power.c
    src/core/work.c
    src/dev/font8x16.c
    src/dev/framebuffer.c
    src/dev/hpet.c
    src/dev/pit.c
    src/dev/rtc.c
    src/dev/serial.c
    src/dev/timer.c
    src/mm/kheap.c
    src/mm/pmm.c
    src/mm/vmm.c)
target_include_directories(kernel PRIVATE src "${PROJECT_SOURCE_DIR}/boot/include")
target_link_libraries(kernel PRIVATE dos64_base dos64_mm)

# Frame pointers let the panic screen walk the stack.
target_compile_options(kernel PRIVATE -fno-omit-frame-pointer)

dos64_stage_file(TARGET kernel DESTINATION DOS64.SYS)