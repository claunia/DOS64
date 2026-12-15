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
 * @file monitor.c
 * @brief Built-in debug monitor on COM1.
 *
 * A line-based command interpreter on the serial port, for developers and runtime tests. COM1 is polled every 10 ms
 * from deferred work. Type help for the commands.
 */

#include <base/string.h>

#include "core/log.h"
#include "core/monitor.h"
#include "core/panic.h"
#include "core/power.h"
#include "core/work.h"
#include "dev/rtc.h"
#include "dev/serial.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "mm/pmm.h"

#define POLL_INTERVAL 10  ///< Milliseconds between polls of COM1.
#define LINE_MAX      80

static char     line[LINE_MAX];
static uint32_t length;
static bool     poll_queued;

static void command_help(void) { klog("monitor", "commands: help, mem, time, uptime, fault, panic, reboot, poweroff"); }

static void command_mem(void)
{
    klog("monitor", "%llu MiB of RAM, %llu MiB free, %zu bytes of kernel heap in use",
         (unsigned long long)(pmm_total_pages() / 256), (unsigned long long)(pmm_free_pages() / 256),
         kheap_bytes_in_use());
}

static void command_time(void)
{
    rtc_time t;

    if(rtc_get(&t))
        klog("monitor", "%04u-%02u-%02u %02u:%02u:%02u", t.year, t.month, t.day, t.hour, t.minute, t.second);
    else
        klog("monitor", "the clock cannot be read");
}

static void command_uptime(void)
{
    uint64_t ms = timer_ticks();

    klog("monitor", "up %llu.%03llu s, %llu DOS ticks", (unsigned long long)(ms / 1000),
         (unsigned long long)(ms % 1000), (unsigned long long)timer_dos_ticks());
}

static void execute(void)
{
    line[length] = '\0';

    if(!length) return;

    if(!base_strcmp(line, "help"))
        command_help();
    else if(!base_strcmp(line, "mem"))
        command_mem();
    else if(!base_strcmp(line, "time"))
        command_time();
    else if(!base_strcmp(line, "uptime"))
        command_uptime();
    else if(!base_strcmp(line, "fault"))
    {
        klog("monitor", "writing to an unmapped address");
        *(volatile uint64_t *)0xFFFF900000000000ULL = 0;
    }
    else if(!base_strcmp(line, "panic"))
        panic("panic requested from the monitor");
    else if(!base_strcmp(line, "reboot"))
        power_reboot();
    else if(!base_strcmp(line, "poweroff"))
        power_off();
    else
        klog("monitor", "unknown command '%s', type help", line);
}

static void poll(void *argument)
{
    int c;

    (void)argument;
    poll_queued = false;

    while((c = serial_getc()) >= 0)
    {
        if(c == '\r' || c == '\n')
        {
            serial_putc('\n');
            execute();
            length = 0;
        }
        else if((c == 8 || c == 127) && length)
        {
            length--;
            serial_putc('\b');
            serial_putc(' ');
            serial_putc('\b');
        }
        else if(c >= ' ' && c < 127 && length < LINE_MAX - 1)
        {
            line[length++] = (char)c;
            serial_putc((char)c);
        }
    }
}

static void on_tick(uint64_t ticks)
{
    if(ticks % POLL_INTERVAL || poll_queued) return;

    poll_queued = work_defer(poll, NULL);
}

void monitor_init(void)
{
    timer_on_tick(on_tick);
    klog("monitor", "debug monitor on COM1, type help");
}