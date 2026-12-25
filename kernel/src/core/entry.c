// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file entry.c
 * @brief Kernel entry point and start-up sequence.
 *
 * The loader calls kernel_entry with interrupts disabled, on its page tables and a 64 KiB stack in the direct map. The
 * entry point checks the boot information and brings the kernel up one subsystem at a time.
 */

#include <base/string.h>
#include <part/part.h>

#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "arch/fpu.h"
#include "arch/gdt.h"
#include "arch/idt.h"
#include "arch/irq.h"
#include "arch/smp.h"
#include "arch/user.h"
#include "audio/audio.h"
#include "audio/beep.h"
#include "block/bcache.h"
#include "block/block.h"
#include "block/cdplay.h"
#include "bluetooth/bluetooth.h"
#include "bus/pci.h"
#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/hwinfo.h"
#include "core/kernel.h"
#include "core/log.h"
#include "storage/ahci.h"
#include "storage/fdc.h"
#include "storage/nvme.h"
#include "usb/core.h"
#include "usb/ehci.h"
#include "usb/ohci.h"
#include "usb/uhci.h"
#include "usb/xhci.h"
#ifdef DOS64_DEBUG_MONITOR
#include "core/monitor.h"
#endif
#include "core/clock.h"
#include "core/drivers.h"
#include "core/ipstack.h"
#include "core/nls.h"
#include "core/packet.h"
#include "core/power.h"
#include "core/powersave.h"
#include "core/redirect.h"
#include "core/sockets.h"
#include "core/startup.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/framebuffer.h"
#include "dev/joystick.h"
#include "dev/mouse.h"
#include "dev/refresh.h"
#include "dev/rtc.h"
#include "dev/serial.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/ifsboot.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/append.h"
#include "proc/break.h"
#include "proc/callback.h"
#include "proc/critical.h"
#include "proc/dirs.h"
#include "proc/exec.h"
#include "proc/files.h"
#include "proc/handles.h"
#include "proc/hooks.h"
#include "proc/lowmem.h"
#include "proc/modules.h"
#include "proc/process.h"
#include "proc/protect.h"
#include "proc/syscalls.h"
#include "wifi/wifi.h"

const dos64_boot_info *boot_info;

/** Checks that the loader passed boot information this kernel understands. */
static bool boot_info_valid(const dos64_boot_info *info)
{
    if(info->magic != DOS64_BOOTINFO_MAGIC)
    {
        klog("kernel", "invalid boot information: bad magic %llx", (unsigned long long)info->magic);
        return false;
    }

    if(info->version < DOS64_BOOTINFO_VERSION || info->size < sizeof(dos64_boot_info))
    {
        klog("kernel", "boot information version %u, size %u, is older than this kernel needs", info->version,
             info->size);
        return false;
    }

    if(info->direct_map_virtual != DIRECT_MAP_BASE)
    {
        klog("kernel", "the direct map is at %llx, not where the kernel expects it",
             (unsigned long long)info->direct_map_virtual);
        return false;
    }

    return true;
}

/**
 * With log=screen, paints square @p step at the top of the screen through the loader's direct map, as the loader does
 * for its last steps (D077), until the log itself can show on the screen.
 */
static void progress(const dos64_boot_info *info, unsigned step)
{
    const dos64_framebuffer *fb = &info->framebuffer;

    if(!(info->flags & DOS64_BOOT_LOG_SCREEN) || !fb->base || fb->width < 24 * (step + 1) + 8 || fb->height < 24)
        return;

    for(uint32_t y = 4; y < 20; y++)
    {
        uint32_t *row = (uint32_t *)(info->direct_map_virtual + fb->base + (uint64_t)y * fb->pitch);

        for(uint32_t x = 8 + 24 * step; x < 24 + 24 * step; x++) row[x] = 0x00FFFFFF;
    }
}

__attribute__((ms_abi)) _Noreturn void kernel_entry(dos64_boot_info *info)
{
    // Before the first line of the log: COM1 may be the programs' alone.
    klog_serial(!(info->flags & DOS64_BOOT_LOG_NO_SERIAL));
    progress(info, 4);
    serial_init();
    progress(info, 5);
    klog("kernel", "DOS64 kernel starting");

    if(!boot_info_valid(info)) cpu_halt_forever();

    progress(info, 6);

    boot_info = info;

    klog("kernel", "kernel at %p, %llu KiB, physical %llx", (void *)info->kernel_virtual,
         (unsigned long long)(info->kernel_size / 1024), (unsigned long long)info->kernel_physical);

    if(framebuffer_init())
    {
        // LOADER.INI's log=screen: the log on the screen, to see how far start-up goes without a serial port.
        if(info->flags & DOS64_BOOT_LOG_SCREEN) klog_screen(true);

        klog("video", "framebuffer %ux%u", framebuffer_width(), framebuffer_height());
    }
    else
        klog("video", "no framebuffer");

    gdt_init();
    idt_init();
    fpu_init();
    user_init();
    syscall_init();
    process_init();
    exec_init();
    modules_init();
    drivers_init();
    handles_init();
    files_init();
    dirs_init();
    append_syscalls_init();
    protect_syscalls_init();
    power_syscalls_init();
    break_init();
    critical_init();
    hooks_init();
    console_syscalls_init();
    drive_syscalls_init();
    fsattach_syscalls_init();
    ioctl_syscalls_init();
    memory_syscalls_init();
    lowmem_syscalls_init();
    sysinfo_syscalls_init();
    debug_syscalls_init();
    ports_syscalls_init();
    system_syscalls_init();
    time_syscalls_init();
    video_syscalls_init();
    nls_syscalls_init();
    mouse_syscalls_init();
    joystick_syscalls_init();
    bluetooth_syscalls_init();
    pen_syscalls_init();
    dpmi_syscalls_init();
    audio_syscalls_init();
    cd_audio_syscalls_init();
    beep_syscalls_init();
    hwinfo_syscalls_init();
    ipstack_syscalls_init();
    sockets_syscalls_init();
    packet_syscalls_init();
    redirect_syscalls_init();
    wifi_syscalls_init();
    pmm_init();
    vmm_init();
    framebuffer_map_write_combining();
    kheap_init();
    ifs_boot_take(boot_info);  // Before the loader's memory is taken back.
    callback_init();
    acpi_init();
    irq_init();
    timer_init();
    cpu_enable_interrupts();
    rtc_init();
    clock_init();
    refresh_init();

    // Nothing from the firmware's boot services memory is needed any more: the kernel has its own descriptor tables
    // and stacks, and has read the ACPI tables, which live in their own memory.
    smp_park_others();
    pmm_reclaim_boot_memory();
    pci_init();
    acpi_namespace_init();
    pci_acpi_init();
    serial_start();
    bcache_init(bcache_default_buffers());
    ahci_init();
    nvme_init();

    // The user's own quirks of USB disks, for those found as the controllers start (D346).
    char usb_quirks[sizeof(boot_info->usb_storage_quirks)];

    base_memcpy(usb_quirks, boot_info->usb_storage_quirks, sizeof(usb_quirks));
    usb_quirks[sizeof(usb_quirks) - 1] = '\0';
    usb_storage_user_quirks(usb_quirks);

    xhci_init();
    ehci_init();
    ohci_init();  // After EHCI, which hands its companions the full and low speed ports.
    uhci_init();
    fdc_init();

    for(uint32_t i = 0; i < block_count(); i++)
    {
        block_device *disk = block_get(i);

        // USB disks scanned theirs as they came.
        if(disk->kind == BLOCK_DISK && disk->scheme == PART_SCHEME_NONE && !disk->whole_volume)
            block_scan_partitions(disk);
    }

    drives_init();
    vfs_init();
    ifs_boot();  // The boot drive's file system driver, before anything else is read (D392).
    vfs_show_boot_drive();

    // With log=screen the log goes on in the console's text, so that a start-up that stops in CONFIG.SYS, in loading
    // the shell or in a driver shows where.
    if(screen_init())
    {
        klog_screen_console();
        klog("console", "text screen %ux%u", screen_columns(), screen_rows());
    }

    if(!keyboard_init()) klog("console", "no keyboard");

    mouse_init();

    if(framebuffer_available()) con_init();

    startup_config();
#ifdef DOS64_DEBUG_MONITOR
    monitor_init();
#endif
    klog("kernel", "DOS64: kernel ready");

    startup_shell();
}