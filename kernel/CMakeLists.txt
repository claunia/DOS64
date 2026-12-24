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
    src/acpi/aml/field.c
    src/acpi/aml/floppy.c
    src/acpi/aml/interp.c
    src/acpi/aml/namespace.c
    src/acpi/aml/object.c
    src/acpi/aml/power.c
    src/acpi/aml/resource.c
    src/acpi/aml/serial.c
    src/acpi/namespace.c
    src/arch/apic.c
    src/audio/audio.c
    src/audio/beep.c
    src/audio/mixer.c
    src/arch/fpu.c
    src/arch/gdt.c
    src/arch/idt.c
    src/arch/irq.c
    src/arch/isr.S
    src/arch/pic.c
    src/arch/smp.c
    src/arch/syscall.S
    src/arch/user.c
    src/arch/watch.c
    src/arch/xstate.c
    src/block/bcache.c
    src/block/cache.c
    src/block/cdaudio.c
    src/block/cdplay.c
    src/block/block.c
    src/block/partitions.c
    src/bus/pci.c
    src/console/con.c
    src/console/access.c
    src/console/keyboard.c
    src/console/keyevents.c
    src/console/rawkeys.c
    src/console/graphics.c
    src/console/screen.c
    src/console/serialkeys.c
    src/console/showsounds.c
    src/core/entry.c
    src/core/log.c
    src/core/nls.c
    src/core/panic.c
    src/core/power.c
    src/core/powersave.c
    src/core/bootmenu.c
    src/core/clock.c
    src/core/config.c
    src/core/tz.c
    src/core/startup.c
    src/core/drivers.c
    src/core/hardware.c
    src/core/hwinfo.c
    src/core/syscall.c
    src/core/work.c
    src/dev/chardev.c
    src/dev/framebuffer.c
    src/fs/builtin.c
    src/fs/drives.c
    src/fs/fsh.c
    src/fs/ifs.c
    src/fs/passwords.c
    src/fs/security.c
    src/fs/vfs.c
    src/dev/hpet.c
    src/dev/i8042.c
    src/dev/joystick.c
    src/dev/joystick_calibration.c
    src/dev/mouse.c
    src/dev/mouse_state.c
    src/dev/pen.c
    src/dev/ps2_packet.c
    src/dev/pit.c
    src/dev/ports.c
    src/dev/ps2kbd.c
    src/dev/ps2mouse.c
    src/dev/random.c
    src/dev/rtc.c
    src/dev/serial.c
    src/dev/uart.c
    src/dev/timer.c
    src/mm/kheap.c
    src/mm/heap.c
    src/mm/page_runs.c
    src/mm/pmm.c
    src/mm/vmm.c
    src/proc/break.c
    src/proc/callback.c
    src/proc/console.c
    src/proc/critical.c
    src/proc/debug.c
    src/proc/append.c
    src/proc/dirs.c
    src/proc/drive.c
    src/proc/exec.c
    src/proc/modules.c
    src/proc/files.c
    src/proc/fsattach.c
    src/proc/handles.c
    src/proc/locks.c
    src/proc/sharing.c
    src/proc/hooks.c
    src/proc/ioctl.c
    src/proc/memory.c
    src/proc/mouse.c
    src/proc/pen.c
    src/proc/ports.c
    src/proc/process.c
    src/proc/protect.c
    src/proc/sysinfo.c
    src/proc/system.c
    src/proc/time.c
    src/proc/umem.c
    src/proc/lowmem.c
    src/proc/dpmi.c
    src/proc/video.c
    ../drivers/fs/fsd.c)
# The built-in code page 437 fonts, from the FreeDOS CPIDOS package.
set(DOS64_EGA_CPI "${PROJECT_SOURCE_DIR}/third_party/cpidos/decompressed/EGA.CPI")

foreach(height 16 8)
    set(font_source "${CMAKE_CURRENT_BINARY_DIR}/fonts/font_cp437_8x${height}.c")

    add_custom_command(OUTPUT "${font_source}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/fonts"
        COMMAND "${DOS64_CPI2C}" --input "${DOS64_EGA_CPI}" --codepage 437 --height ${height}
                --symbol font_cp437_8x${height} --output "${font_source}" --spdx GPL-2.0-or-later
                --origin "FreeDOS CPIDOS 3.0a, by Henrique Peron"
        DEPENDS dos64_host_tools "${DOS64_EGA_CPI}"
        COMMENT "Generating the code page 437 8x${height} font"
        VERBATIM)
    target_sources(kernel PRIVATE "${font_source}")
endforeach()

# The code page fonts the console takes when COUNTRY= or CHCP choose another code page, in \\DOS64.
foreach(cpi EGA EGA2 EGA3 EGA4 EGA5 EGA6 EGA7 EGA8 EGA9 EGA10 EGA11 EGA12 EGA13 EGA14 EGA15 EGA16 EGA17 EGA18)
    dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/cpidos/decompressed/${cpi}.CPI"
                     DESTINATION DOS64/${cpi}.CPI)
endforeach()

target_include_directories(kernel PRIVATE src include "${PROJECT_SOURCE_DIR}/boot/include"
                                          "${PROJECT_SOURCE_DIR}/drivers/fs")

# The functions <dos64/driver.h> declares are exported, and dos64krnl.lib lets drivers import them.
target_compile_definitions(kernel PRIVATE DOS64_KERNEL_BUILD=1)

# DOS64's version, which VER shows, is the project's, which the packages have too.
target_compile_definitions(kernel PRIVATE DOS64_MAJOR=${PROJECT_VERSION_MAJOR} DOS64_MINOR=${PROJECT_VERSION_MINOR}
                                          DOS64_PATCH=${PROJECT_VERSION_PATCH})
set(DOS64_KERNEL_IMPORT_LIBRARY "${CMAKE_CURRENT_BINARY_DIR}/dos64krnl.lib" CACHE INTERNAL "")
target_link_options(kernel PRIVATE "LINKER:--out-implib,${DOS64_KERNEL_IMPORT_LIBRARY}")
target_link_libraries(kernel PRIVATE dos64_base dos64_cpi dos64_dpmi dos64_floppy dos64_fs dos64_kbd dos64_nls
                                     dos64_part dos64_pe dos64_undelete)

# The debug monitor on COM1 is for developers and runtime tests; release builds leave it out by default.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(DOS64_DEBUG_MONITOR_DEFAULT ON)
else()
    set(DOS64_DEBUG_MONITOR_DEFAULT OFF)
endif()

option(DOS64_DEBUG_MONITOR "Build the COM1 debug monitor into the kernel" ${DOS64_DEBUG_MONITOR_DEFAULT})

if(DOS64_DEBUG_MONITOR)
    target_sources(kernel PRIVATE src/core/monitor.c)
    target_compile_definitions(kernel PRIVATE DOS64_DEBUG_MONITOR=1)
endif()

# Frame pointers let the panic screen walk the stack.
target_compile_options(kernel PRIVATE -fno-omit-frame-pointer)

dos64_stage_file(TARGET kernel DESTINATION DOS64.SYS)

# IANA's time zones, compiled by zic from third_party/tz (public domain) to the TZif files that CONFIG.SYS's TZ=
# names, in \DOS64\ZONEINFO, as Europe\Madrid (D255). Slim files: the rules after the last transition are their
# footers'. Beside them, the database as libc++'s <chrono> reads it, tzdata.zi and leap-seconds.list (D275).
find_program(DOS64_AWK NAMES gawk awk REQUIRED)
set(tz "${PROJECT_SOURCE_DIR}/third_party/tz")
set(tz_regions africa antarctica asia australasia europe northamerica southamerica etcetera backward)
set(zoneinfo "${DOS64_STAGE_DIR}/DOS64/ZONEINFO")
set(zoneinfo_stamp "${CMAKE_CURRENT_BINARY_DIR}/zoneinfo.stamp")
list(TRANSFORM tz_regions PREPEND "${tz}/" OUTPUT_VARIABLE tz_sources)

add_custom_command(OUTPUT "${zoneinfo_stamp}"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${zoneinfo}"
    COMMAND "${DOS64_ZIC}" -b slim -d "${zoneinfo}" ${tz_regions}
    COMMAND "${CMAKE_COMMAND}" "-DTZ=${tz}" "-DAWK=${DOS64_AWK}" "-DOUTPUT=${zoneinfo}/tzdata.zi"
            -P "${PROJECT_SOURCE_DIR}/cmake/TzdataZi.cmake"
    COMMAND "${CMAKE_COMMAND}" -E copy "${tz}/leap-seconds.list" "${zoneinfo}/leap-seconds.list"
    COMMAND "${CMAKE_COMMAND}" -E touch "${zoneinfo_stamp}"
    WORKING_DIRECTORY "${tz}"
    DEPENDS dos64_host_tools ${tz_sources} "${tz}/leap-seconds.list" "${PROJECT_SOURCE_DIR}/cmake/TzdataZi.cmake"
    COMMENT "Compiling IANA's time zones to DOS64\\ZONEINFO"
    VERBATIM)
add_custom_target(stage-zoneinfo DEPENDS "${zoneinfo_stamp}")
dos64_stage_tree(TARGET stage-zoneinfo STAMP "${zoneinfo_stamp}")