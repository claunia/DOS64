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
 * @file chrioctl.c
 * @brief CHRIOCTL.SYS: a test driver of character devices with the IOCTL, open and close functions of driver ABI 20.
 *
 * It adds IOCTL$, whose control channel is a chrioctl_state, which counts the opens and closes it is told of and may
 * refuse opens, and OLDABI$, added by dos64k_add_char_device() from a structure laid out as drivers built before ABI 20
 * have it, followed by pointers that are not functions: the kernel must not read them. CHRTEST.EXE checks both.
 */

#include <stddef.h>
#include <stdint.h>

#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "chrioctl.h"

static chrioctl_state state;

static void copy(void *to, const void *from, size_t bytes)
{
    for(size_t i = 0; i < bytes; i++) ((uint8_t *)to)[i] = ((const uint8_t *)from)[i];
}

static int64_t ioctl_read(void *context, void *buffer, size_t length)
{
    static const char text[] = "ioctl";

    (void)context;

    if(length > sizeof(text) - 1) length = sizeof(text) - 1;

    copy(buffer, text, length);
    return (int64_t)length;
}

static int64_t ioctl_control(void *context, unsigned function, void *buffer, size_t length)
{
    (void)context;

    // The whole structure, or nothing: a shorter one is not the device's.
    if(length < sizeof(state)) return -DOS64_E_INVALID_DATA;

    if(function == DOS64_IOCTL_READ_CONTROL)
    {
        copy(buffer, &state, sizeof(state));
        return sizeof(state);
    }

    if(function == DOS64_IOCTL_WRITE_CONTROL)
    {
        const chrioctl_state *in = buffer;

        state.value  = in->value;
        state.refuse = in->refuse;
        return sizeof(state);
    }

    return -DOS64_E_INVALID_FUNCTION;
}

static int ioctl_open(void *context)
{
    (void)context;

    if(state.refuse)
    {
        state.refused++;
        return -DOS64_E_ACCESS_DENIED;
    }

    state.opens++;
    return 0;
}

static void ioctl_close(void *context)
{
    (void)context;
    state.closes++;
}

static const dos64_char_device ioctl_device = {
    .name  = "IOCTL$",
    .read  = ioctl_read,
    .ioctl = ioctl_control,
    .open  = ioctl_open,
    .close = ioctl_close,
};

static int64_t old_read(void *context, void *buffer, size_t length)
{
    static const char text[] = "old";

    (void)context;

    if(length > sizeof(text) - 1) length = sizeof(text) - 1;

    copy(buffer, text, length);
    return (int64_t)length;
}

/** A device as ABI 19's header declared it, then what an older driver may have after it: anything. */
static const struct
{
    const char *name;
    void       *context;
    int64_t (*read)(void *context, void *buffer, size_t length);
    int64_t (*write)(void *context, const void *buffer, size_t length);
    int (*input_ready)(void *context);
    uintptr_t after[3];
} old_device = {
    "OLDABI$", NULL, old_read, NULL, NULL, {1, 2, 3}
};

int DriverEntry(const dos64_driver_info *info)
{
    if(info->abi >= 20) state.loaded |= CHRIOCTL_ABI_20;

    // A size that does not even hold ABI 19's members is refused.
    if(dos64k_add_char_device_size(&ioctl_device, offsetof(dos64_char_device, input_ready)) ==
       -DOS64_E_INVALID_PARAMETER)
        state.loaded |= CHRIOCTL_SMALL_REFUSED;

    if(dos64k_add_char_device((const dos64_char_device *)&old_device) == 0) state.loaded |= CHRIOCTL_OLD_ADDED;

    int r = dos64k_add_char_device_size(&ioctl_device, sizeof(ioctl_device));

    dos64k_print("CHRIOCTL.SYS: IOCTL$ %s, checks %x", r ? "refused" : "added", (unsigned)state.loaded);
    return r;
}