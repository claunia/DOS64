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
 * @file power.c
 * @brief Restarting and switching off the machine.
 */

#include <efi.h>

#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "block/bcache.h"
#include "core/clock.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/power.h"
#include "dev/font.h"
#include "dev/framebuffer.h"
#include "dev/hpet.h"
#include "dev/rtc.h"
#include "fs/vfs.h"
#include "storage/nvme.h"
#include "usb/xhci.h"

#include <base/string.h>

#define WAKES       8
#define WAKE_MARGIN 10  ///< Seconds a wake time must be ahead when the computer switches off, for it to be off by then.

/** The times programs want the computer switched on at, each under its name (D270). */
static struct
{
    char    name[POWER_WAKE_NAME];
    int64_t seconds;  ///< UTC since 1970; 0 when free.
} wakes[WAKES];

bool power_wake_get(const char *name, int64_t *seconds)
{
    for(int i = 0; i < WAKES; i++)
        if(wakes[i].seconds && !base_strcasecmp(wakes[i].name, name))
        {
            *seconds = wakes[i].seconds;
            return true;
        }

    return false;
}

bool power_wake_set(const char *name, int64_t seconds)
{
    int free = -1;

    for(int i = 0; i < WAKES; i++)
        if(wakes[i].seconds && !base_strcasecmp(wakes[i].name, name))
        {
            wakes[i].seconds = seconds;
            return true;
        }
        else if(!wakes[i].seconds && free < 0)
            free = i;

    if(!seconds) return true;

    if(free < 0) return false;

    base_strlcpy(wakes[free].name, name, sizeof(wakes[free].name));
    wakes[free].seconds = seconds;
    return true;
}

/** Sets the earliest wake time still ahead into the RTC's alarm, or turns the alarm off: true when one is set. */
static bool arm_wake(void)
{
    int64_t now  = clock_utc() / 1000000;
    int     next = -1;

    for(int i = 0; i < WAKES; i++)
        if(wakes[i].seconds > now + WAKE_MARGIN && (next < 0 || wakes[i].seconds < wakes[next].seconds)) next = i;

    if(next < 0)
    {
        rtc_set_wake(NULL);
        return false;
    }

    rtc_time local = clock_local_of(wakes[next].seconds), rtc = clock_rtc_of(wakes[next].seconds);
    bool     set = rtc_set_wake(&rtc);

    klog("power", "%s the computer on at %04u-%02u-%02u %02u:%02u:%02u for %s",
         set ? "the RTC's alarm switches" : "the RTC's alarm cannot switch", local.year, local.month, local.day,
         local.hour, local.minute, local.second, wakes[next].name);
    return set;
}

static void uefi_reset(EFI_RESET_TYPE type)
{
    EFI_RUNTIME_SERVICES *runtime = (EFI_RUNTIME_SERVICES *)boot_info->uefi_runtime_services_virtual;

    if(runtime) runtime->ResetSystem(type, EFI_SUCCESS, 0, NULL);
}

/** Waits with interrupts off: on the HPET when there is one, else about a microsecond for each port write. */
static void delay_ms(uint32_t milliseconds)
{
    if(hpet_available())
        hpet_delay_us((uint64_t)milliseconds * 1000);
    else
        for(uint32_t i = 0; i < milliseconds * 1000; i++) io_wait();
}

_Noreturn void power_reboot(void)
{
    klog_draw_at_once();
    klog("power", "restarting");
    vfs_flush_all();
    bcache_flush(NULL);
    nvme_shutdown();
    xhci_shutdown();
    cpu_disable_interrupts();

    // As Linux does: the ACPI reset register first, then the chipset's reset control register (CF9h, a full reset),
    // then the keyboard controller, and the firmware's ResetSystem last: on a real machine it took a page fault.
    if(acpi_info.has_reset_register && acpi_info.reset_register.space == ACPI_SPACE_IO)
    {
        klog("power", "restarting through the ACPI reset register");
        outb((uint16_t)acpi_info.reset_register.address, acpi_info.reset_value);
        delay_ms(500);
    }

    klog("power", "restarting through the reset control register (CF9h)");
    outb(0xCF9, 0x02);
    io_wait();
    outb(0xCF9, 0x06);
    delay_ms(500);

    // Pulse the reset line through the keyboard controller, once its input buffer is empty.
    klog("power", "restarting through the keyboard controller");

    for(int i = 0; i < 100000 && (inb(0x64) & 0x02); i++) cpu_pause();

    outb(0x64, 0xFE);
    delay_ms(500);

    klog("power", "restarting through the firmware (ResetSystem)");
    uefi_reset(EfiResetCold);

    // As a last resort, a triple fault: an empty IDT makes any exception unrecoverable.
    struct __attribute__((packed))
    {
        uint16_t limit;
        uint64_t base;
    } empty = {0, 0};

    __asm__ volatile("lidt %0; int3" : : "m"(empty));
    cpu_halt_forever();
}

_Noreturn void power_off(void)
{
    // Each step is logged and drawn at once: the last line on the screen says where a machine that does not switch
    // off stopped.
    klog_draw_at_once();
    klog("power", "switching off: closing the volumes and writing the disk buffers");
    vfs_flush_all();
    bcache_flush(NULL);
    klog("power", "shutting down the NVMe controllers");
    nvme_shutdown();
    klog("power", "halting the USB controllers");
    xhci_shutdown();

    bool wake = arm_wake();

    // ACPI's S5 first, as Linux does: the firmware's ResetSystem hangs on some machines instead of returning. It comes
    // second, for machines without the S5 state. \_PTS(5) tells the firmware first, with interrupts still on.
    aml_namespace *ns = acpi_namespace();

    if(ns)
    {
        // In ACPI mode, as under any ACPI operating system: \_PTS may wait for what only answers there.
        acpi_enable_mode();

        klog("power", "running \\_PTS(5)");

        aml_object *argument = aml_integer(ns, 5), *result = NULL;

        if(acpi_evaluate(NULL, "\\_PTS", &argument, 1, &result) == AML_OK && result) aml_unref(ns, result);

        aml_unref(ns, argument);
        klog("power", "\\_PTS(5) done");
    }

    cpu_disable_interrupts();

    acpi_power_off(wake);
    klog("power", "asking the firmware (ResetSystem)");
    uefi_reset(EfiResetShutdown);

    klog("power", "the firmware cannot switch off; it is now safe to turn off your computer");

    if(framebuffer_available())
    {
        static const char message[] = "It is now safe to turn off your computer.";
        uint32_t          width     = (uint32_t)(sizeof(message) - 1) * FONT_WIDTH;
        uint32_t          x         = (framebuffer_width() - width) / 2;
        uint32_t          y         = (framebuffer_height() - FONT_HEIGHT) / 2;

        framebuffer_fill(0, 0, framebuffer_width(), framebuffer_height(), 0x000000);

        for(uint32_t i = 0; message[i]; i++)
            framebuffer_draw_char(x + i * FONT_WIDTH, y, (unsigned char)message[i], 0xFFAA00, 0x000000);
    }

    cpu_halt_forever();
}