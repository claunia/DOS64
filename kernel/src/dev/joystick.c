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
 * @file joystick.c
 * @brief The kernel's joysticks and gamepads: each device's axes, hats and buttons, which programs read (D349).
 *
 * Devices sit in slots that their drivers' numbers name; programs number them in the order they were plugged in.
 * Reports come in interrupts, so the state is written and read with interrupts disabled.
 */

#include <base/string.h>

#include "arch/cpu.h"
#include "core/log.h"
#include "core/syscall.h"
#include "dev/joystick.h"
#include "dev/joystick_calibration.h"

typedef struct
{
    bool                            used;
    uint32_t                        id;
    joystick_description            description;
    dos64_joystick_axis_calibration calibration[DOS64_JOYSTICK_AXES];  ///< In use.
    int32_t                         axes[DOS64_JOYSTICK_AXES];
    uint8_t                         hats[DOS64_JOYSTICK_HATS];
    uint32_t                        buttons;
    uint32_t                        reports;
} device;

static device                slots[JOYSTICK_DEVICES];
static int                   order[JOYSTICK_DEVICES];  ///< Slots, in the order the devices were plugged in.
static int                   count;
static uint32_t              next_id = 1;
static joystick_calibrations calibrations;

int joystick_register(const joystick_description *d)
{
    uint64_t flags = cpu_save_flags_and_disable();
    int      slot  = -1;

    for(int i = 0; i < JOYSTICK_DEVICES && slot < 0; i++)
        if(!slots[i].used) slot = i;

    if(slot < 0)
    {
        cpu_restore_flags(flags);
        klog("joystick", "%s: too many joysticks", d->name);
        return -1;
    }

    device *j = &slots[slot];

    base_memset(j, 0, sizeof(*j));
    j->used        = true;
    j->id          = next_id++;
    j->description = *d;

    if(j->description.axis_count > DOS64_JOYSTICK_AXES) j->description.axis_count = DOS64_JOYSTICK_AXES;
    if(j->description.hat_count > DOS64_JOYSTICK_HATS) j->description.hat_count = DOS64_JOYSTICK_HATS;
    if(j->description.button_count > DOS64_JOYSTICK_BUTTONS) j->description.button_count = DOS64_JOYSTICK_BUTTONS;

    j->description.name[sizeof(j->description.name) - 1] = '\0';
    base_memset(j->hats, DOS64_JOYSTICK_HAT_CENTERED, sizeof(j->hats));

    // At rest until the first report.
    for(int i = 0; i < j->description.axis_count; i++) j->axes[i] = d->calibration[i].center;

    joystick_calibrations_for(&calibrations, d->vendor, d->product, d->calibration, j->calibration);
    order[count++] = slot;
    cpu_restore_flags(flags);

    klog("joystick", "%u: %s (%04x:%04x), %u axes, %u hats, %u buttons", count - 1, j->description.name, d->vendor,
         d->product, j->description.axis_count, j->description.hat_count, j->description.button_count);
    return slot;
}

void joystick_unregister(int slot)
{
    if(slot < 0 || slot >= JOYSTICK_DEVICES) return;

    uint64_t flags = cpu_save_flags_and_disable();

    for(int i = 0; i < count; i++)
        if(order[i] == slot)
        {
            for(int k = i; k + 1 < count; k++) order[k] = order[k + 1];

            count--;
            break;
        }

    slots[slot].used = false;
    cpu_restore_flags(flags);
}

void joystick_report(int slot, const int32_t *axes, const uint8_t *hats, uint32_t buttons)
{
    if(slot < 0 || slot >= JOYSTICK_DEVICES) return;

    uint64_t flags = cpu_save_flags_and_disable();
    device  *j     = &slots[slot];

    if(j->used)
    {
        for(int i = 0; i < j->description.axis_count; i++) j->axes[i] = axes[i];
        for(int i = 0; i < j->description.hat_count; i++)
            j->hats[i] = hats[i] < 8 ? hats[i] : DOS64_JOYSTICK_HAT_CENTERED;

        j->buttons = j->description.button_count < 32 ? buttons & ((1U << j->description.button_count) - 1) : buttons;
        j->reports++;
    }

    cpu_restore_flags(flags);
}

/** Reads the size a program set at the start of its structure: an error when it is less than @p needed. */
static int64_t check_size(const void *structure, uint32_t needed)
{
    uint32_t size;
    int64_t  status = user_read(&size, structure, sizeof(size));

    if(status < 0) return status;

    return size < needed ? SYSCALL_ERROR(DOS64_E_INVALID_DATA) : 0;
}

/** Copies device @p index under disabled interrupts; false past the last. */
static bool copy_device(uint64_t index, device *out)
{
    uint64_t flags = cpu_save_flags_and_disable();
    bool     found = index < (uint64_t)count;

    if(found) *out = slots[order[index]];

    cpu_restore_flags(flags);
    return found;
}

static int64_t sys_info(syscall_frame *frame)
{
    void   *to     = (void *)SYSCALL_ARG1(frame);
    int64_t status = check_size(to, sizeof(dos64_joystick_info));
    device  j;

    if(status < 0) return status;
    if(!copy_device(SYSCALL_ARG0(frame), &j)) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_joystick_info out = {.size         = sizeof(out),
                               .id           = j.id,
                               .vendor       = j.description.vendor,
                               .product      = j.description.product,
                               .kind         = j.description.kind,
                               .axis_count   = j.description.axis_count,
                               .hat_count    = j.description.hat_count,
                               .button_count = j.description.button_count};

    base_memcpy(out.axes, j.description.axes, sizeof(out.axes));
    base_strlcpy(out.name, j.description.name, sizeof(out.name));
    return user_write(to, &out, sizeof(out));
}

static int64_t sys_state(syscall_frame *frame)
{
    void   *to     = (void *)SYSCALL_ARG1(frame);
    int64_t status = check_size(to, sizeof(dos64_joystick_state));
    device  j;

    if(status < 0) return status;
    if(!copy_device(SYSCALL_ARG0(frame), &j)) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_joystick_state out = {.size = sizeof(out), .id = j.id, .reports = j.reports, .buttons = j.buttons};

    base_memset(out.hats, DOS64_JOYSTICK_HAT_CENTERED, sizeof(out.hats));

    for(int i = 0; i < j.description.axis_count; i++)
    {
        out.raw[i]  = j.axes[i];
        out.axes[i] = joystick_calibrate(&j.calibration[i], j.axes[i]);
    }

    for(int i = 0; i < j.description.hat_count; i++) out.hats[i] = j.hats[i];

    return user_write(to, &out, sizeof(out));
}

static int64_t sys_get_calibration(syscall_frame *frame)
{
    void   *to     = (void *)SYSCALL_ARG1(frame);
    int64_t status = check_size(to, sizeof(dos64_joystick_calibration));
    device  j;

    if(status < 0) return status;
    if(!copy_device(SYSCALL_ARG0(frame), &j)) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_joystick_calibration out = {
        .size = sizeof(out), .vendor = j.description.vendor, .product = j.description.product};

    base_memcpy(out.axes, j.calibration, sizeof(out.axes));
    return user_write(to, &out, sizeof(out));
}

static int64_t sys_set_calibration(syscall_frame *frame)
{
    const void                *from   = (const void *)SYSCALL_ARG0(frame);
    int64_t                    status = check_size(from, sizeof(dos64_joystick_calibration));
    dos64_joystick_calibration in;

    if(status < 0 || (status = user_read(&in, from, sizeof(in))) < 0) return status;

    uint64_t flags = cpu_save_flags_and_disable();
    bool     kept  = joystick_calibrations_set(&calibrations, &in);

    // The devices of the kind plugged in take it at once.
    for(int i = 0; kept && i < count; i++)
    {
        device *j = &slots[order[i]];

        if(j->description.vendor == in.vendor && j->description.product == in.product)
            joystick_calibrations_for(&calibrations, in.vendor, in.product, j->description.calibration, j->calibration);
    }

    cpu_restore_flags(flags);
    return kept ? 0 : SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

void joystick_syscalls_init(void)
{
    syscall_register(DOS64_SYS_JOYSTICK_INFO, sys_info);
    syscall_register(DOS64_SYS_JOYSTICK_STATE, sys_state);
    syscall_register(DOS64_SYS_JOYSTICK_GET_CALIBRATION, sys_get_calibration);
    syscall_register(DOS64_SYS_JOYSTICK_SET_CALIBRATION, sys_set_calibration);
}