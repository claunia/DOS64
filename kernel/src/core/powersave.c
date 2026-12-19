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
 * @file powersave.c
 * @brief Power management, as MS-DOS's POWER gave it (D205).
 *
 * A program that waits for a key or for time to pass halts the processor in the kernel, whatever the setting. One
 * that polls instead, asking again and again whether a key was pressed or what time it is, keeps the processor busy:
 * with the advanced settings, a run of such calls that found nothing halts it until the next interrupt, which a key,
 * the mouse or the timer raises, after 64 of them (MIN), 8 (REG, the default) or each one (MAX). Any other call ends
 * the run. The status adds how long the processor has been halted, and the AC adapter and the batteries as ACPI
 * describes them.
 */

#include <base/string.h>
#include <dos64/syscalls.h>

#include "acpi/acpi.h"
#include "acpi/aml.h"
#include "core/powersave.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/timer.h"

static uint8_t  setting = DOS64_POWER_ADV_REG;
static uint32_t polls;         ///< Calls in a row that only polled and found nothing.
static uint64_t halted_polls;  ///< Times that halted the program.

/** The polls in a row after which a program is halted, by setting; 0 never. */
static const uint32_t thresholds[] = {0, 0, 64, 8, 1};

/** Whether a call only asked whether something happened, and nothing had. */
static bool found_nothing(uint64_t number, int64_t result)
{
    switch(number)
    {
        case DOS64_SYS_CONSOLE_STATUS:
            return result == 0;
        case DOS64_SYS_KEYBOARD_READ:
            return result == SYSCALL_ERROR(DOS64_E_NOT_READY);
        case DOS64_SYS_TICKS:
        case DOS64_SYS_GET_TIME:
            return true;
        default:
            return false;
    }
}

void power_after_call(uint64_t number, int64_t result)
{
    uint32_t threshold = setting < sizeof(thresholds) / sizeof(thresholds[0]) ? thresholds[setting] : 0;

    if(!threshold || !found_nothing(number, result))
    {
        polls = 0;
        return;
    }

    if(++polls < threshold) return;

    polls = 0;
    halted_polls++;
    kernel_wait();
}

static int64_t sys_power_setting(syscall_frame *frame)
{
    int64_t wanted = (int64_t)SYSCALL_ARG0(frame), old = setting;

    if(wanted < 0) return old;

    if(wanted > DOS64_POWER_ADV_MAX) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    setting = (uint8_t)wanted;
    polls   = 0;
    return old;
}

static int64_t sys_power_status(syscall_frame *frame)
{
    dos64_power_status out;
    uint32_t           size;
    int64_t            status = user_read(&size, (const void *)SYSCALL_ARG0(frame), sizeof(size));

    if(status < 0) return status;

    if(size < sizeof(out)) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    base_memset(&out, 0, sizeof(out));
    out.size         = sizeof(out);
    out.setting      = setting;
    out.idle_us      = work_idle_microseconds();
    out.up_us        = timer_microseconds();
    out.halted_polls = halted_polls;
    out.ac           = -1;

    aml_namespace *ns = acpi_namespace();

    if(ns)
    {
        out.ac = (int8_t)aml_ac_online(ns);

        aml_battery b;

        for(uint32_t i = 0; i < DOS64_BATTERIES && aml_battery_find(ns, i, &b); i++)
        {
            dos64_battery *d = &out.batteries[out.battery_count++];

            *d = (dos64_battery){.present         = b.present,
                                 .milliamps       = b.milliamps,
                                 .rechargeable    = b.rechargeable,
                                 .state           = b.state,
                                 .design_capacity = b.design_capacity,
                                 .full_capacity   = b.full_capacity,
                                 .remaining       = b.remaining,
                                 .rate            = b.rate,
                                 .design_voltage  = b.design_voltage,
                                 .voltage         = b.voltage,
                                 .warning         = b.warning,
                                 .low             = b.low,
                                 .cycles          = b.cycles};
            base_strlcpy(d->model, b.model, sizeof(d->model));
            base_strlcpy(d->serial, b.serial, sizeof(d->serial));
            base_strlcpy(d->type, b.type, sizeof(d->type));
            base_strlcpy(d->oem, b.oem, sizeof(d->oem));
        }
    }

    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

void power_syscalls_init(void)
{
    syscall_register(DOS64_SYS_POWER_SETTING, sys_power_setting);
    syscall_register(DOS64_SYS_POWER_STATUS, sys_power_status);
}