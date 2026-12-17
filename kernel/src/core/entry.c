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

#include <part/part.h>

#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "arch/fpu.h"
#include "arch/gdt.h"
#include "arch/idt.h"
#include "arch/irq.h"
#include "arch/smp.h"
#include "arch/user.h"
#include "block/bcache.h"
#include "block/block.h"
#include "bus/pci.h"
#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/kernel.h"
#include "core/log.h"
#include "storage/ahci.h"
#include "storage/fdc.h"
#include "storage/nvme.h"
#include "usb/ehci.h"
#include "usb/ohci.h"
#include "usb/uhci.h"
#include "usb/xhci.h"
#ifdef DOS64_DEBUG_MONITOR
#include "core/monitor.h"
#endif
#include "core/drivers.h"
#include "core/nls.h"
#include "core/power.h"
#include "core/session.h"
#include "core/startup.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/framebuffer.h"
#include "dev/mouse.h"
#include "dev/rtc.h"
#include "dev/serial.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/break.h"
#include "proc/callback.h"
#include "proc/critical.h"
#include "proc/dirs.h"
#include "proc/exec.h"
#include "proc/files.h"
#include "proc/handles.h"
#include "proc/hooks.h"
#include "proc/modules.h"
#include "proc/process.h"
#include "proc/syscalls.h"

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

/// The FCH's SMI registers through an uncached device mapping, once the kernel's own memory management runs.
static volatile uint8_t *fch_smi;
static bool              fch_mappable;

/**
 * Diagnostics on AMD processors: waits about 10 ms, so that the firmware's periodic SMIs have time to come, then logs
 * how many SMIs the processor received so far and the FCH's SMI control and SMI status 4 registers. The loader hands
 * over with SMIs handled; on a real machine they stop being handled during the kernel's start-up.
 */
void smi_step(const char *step)
{
    static bool amd, checked, zen;
    uint32_t    a, b, c, d;

    if(!checked)
    {
        cpuid(0, 0, &a, &b, &c, &d);
        amd     = b == 0x68747541 && d == 0x69746E65 && c == 0x444D4163;  // "AuthenticAMD"
        checked = true;
        cpuid(1, 0, &a, &b, &c, &d);

        // Zen (family 17h on): performance counter 0 counts the SMIs received, event 2Bh.
        if(amd && ((a >> 8) & 0xF) + ((a >> 20) & 0xFF) >= 0x17)
        {
            zen = true;
            wrmsr(0xC0010200, 0);
            wrmsr(0xC0010201, 0);
            wrmsr(0xC0010200, 0x2B | 1ULL << 16 | 1ULL << 17 | 1ULL << 22);
        }
    }

    if(!amd) return;

    for(uint64_t start = rdtsc(); rdtsc() - start < 40000000;) cpu_pause();

    uint64_t smis = zen ? rdmsr(0xC0010201) & 0xFFFFFFFFFFFFULL : 0;

    if(!fch_smi && fch_mappable) fch_smi = vmm_map_device(0xFED80000, 4096, VMM_WRITE | VMM_UNCACHED);

    if(!fch_smi)
    {
        klog("smi", "after %s: %llu SMIs received", step, (unsigned long long)smis);
        return;
    }

    uint32_t control = *(volatile uint32_t *)(fch_smi + 0x298);
    uint32_t status  = *(volatile uint32_t *)(fch_smi + 0x290);

    klog("smi", "after %s: %llu SMIs received, SMI control %x, status 4 %x", step, (unsigned long long)smis, control,
         status);
}

__attribute__((ms_abi)) _Noreturn void kernel_entry(dos64_boot_info *info)
{
    progress(info, 4);
    serial_init();
    progress(info, 5);
    klog("kernel", "DOS64 kernel starting");

    if(!boot_info_valid(info)) cpu_halt_forever();

    progress(info, 6);

    boot_info = info;

    klog("kernel", "kernel at %p, %llu KiB, physical %llx", (void *)info->kernel_virtual,
         (unsigned long long)(info->kernel_size / 1024), (unsigned long long)info->kernel_physical);

    smi_step("the kernel's start");

    if(framebuffer_init())
    {
        // LOADER.INI's log=screen: the log on the screen, to see how far start-up goes without a serial port.
        if(info->flags & DOS64_BOOT_LOG_SCREEN) klog_screen(true);

        klog("video", "framebuffer %ux%u", framebuffer_width(), framebuffer_height());
    }
    else
        klog("video", "no framebuffer");

    gdt_init();
    smi_step("gdt_init");
    idt_init();
    smi_step("idt_init");
    fpu_init();
    smi_step("fpu_init");
    user_init();
    smi_step("user_init");
    syscall_init();
    smi_step("syscall_init");
    process_init();
    exec_init();
    modules_init();
    drivers_init();
    handles_init();
    files_init();
    dirs_init();
    break_init();
    critical_init();
    hooks_init();
    console_syscalls_init();
    drive_syscalls_init();
    ioctl_syscalls_init();
    memory_syscalls_init();
    sysinfo_syscalls_init();
    debug_syscalls_init();
    ports_syscalls_init();
    system_syscalls_init();
    time_syscalls_init();
    video_syscalls_init();
    nls_syscalls_init();
    mouse_syscalls_init();
    smi_step("mouse_syscalls_init");
    pmm_init();
    smi_step("pmm_init");
    vmm_init();
    fch_mappable = true;
    smi_step("vmm_init");
    framebuffer_map_write_combining();
    smi_step("framebuffer_map_write_combining");
    kheap_init();
    smi_step("kheap_init");
    callback_init();
    smi_step("callback_init");
    acpi_init();
    smi_step("acpi_init");
    irq_init();
    smi_step("irq_init");
    timer_init();
    smi_step("timer_init");
    cpu_enable_interrupts();
    smi_step("cpu_enable_interrupts");
    rtc_init();
    smi_step("rtc_init");

    // Nothing from the firmware's boot services memory is needed any more: the kernel has its own descriptor tables
    // and stacks, and has read the ACPI tables, which live in their own memory.
    if(info->smi_probe[0] | info->smi_probe[2] | info->smi_probe[4] | info->smi_probe[6])
        klog("acpi",
             "AMD FCH SMI control and status 4 in the loader: at its start %x %x, before leaving the boot services "
             "%x %x, after %x %x, after SetVirtualAddressMap %x %x",
             info->smi_probe[0], info->smi_probe[1], info->smi_probe[2], info->smi_probe[3], info->smi_probe[4],
             info->smi_probe[5], info->smi_probe[6], info->smi_probe[7]);

    acpi_log_smi_state("before parking");
    smp_park_others();
    acpi_log_smi_state("after parking");
    pmm_reclaim_boot_memory();
    pci_init();
    acpi_namespace_init();
    serial_start();
    bcache_init(BCACHE_DEFAULT_BUFFERS);
    ahci_init();
    nvme_init();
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

    if(framebuffer_available()) session_run();

    kernel_idle();
}