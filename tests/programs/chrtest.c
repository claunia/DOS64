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
 * @file chrtest.c
 * @brief Checks character devices' IOCTL, open and close functions with CHRIOCTL.SYS's devices; the failure mask goes
 * to AUX.
 *
 * Needs C:\\TESTS\\CHRIOCTL.SYS loaded, by DEVICE= in CONFIG.SYS or DEVLOAD.
 */

#include <ioctl.h>
#include "../sdk/chrioctl/chrioctl.h"
#include "dos64.h"

static int64_t control(int64_t handle, unsigned function, void *buffer, uint32_t length)
{
    dos64_control_request request = {buffer, length, 0};

    return DOS64_CALL3(DOS64_SYS_IOCTL, handle, function, &request);
}

static int64_t open_device(const char *name) { return DOS64_CALL3(DOS64_SYS_OPEN, name, DOS64_OPEN_READ_WRITE, 0); }

static int64_t info_of(int64_t handle) { return DOS64_CALL3(DOS64_SYS_IOCTL, handle, DOS64_IOCTL_GET_INFO, 0); }

int main(dos64_pib *pib)
{
    int            failed = 0;
    chrioctl_state s, set;
    char           buffer[16];

    (void)pib;

    // IOCTL$: a device with IOCTLs, told of its first open.
    int64_t handle = open_device("IOCTL$");

    if(handle < 0)
        failed |= 1 << 0;
    else
    {
        int64_t info = info_of(handle);

        if(!(info & DOS64_DEVICE_CHAR) || !(info & DOS64_DEVICE_IOCTL)) failed |= 1 << 1;

        if(control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s)) != sizeof(s) || s.opens != 1 || s.closes != 0)
            failed |= 1 << 2;

        if((s.loaded & (CHRIOCTL_SMALL_REFUSED | CHRIOCTL_OLD_ADDED | CHRIOCTL_ABI_20)) !=
           (CHRIOCTL_SMALL_REFUSED | CHRIOCTL_OLD_ADDED | CHRIOCTL_ABI_20))
            failed |= 1 << 3;

        // A write of the control channel reaches the driver, and a read gives it back.
        set       = s;
        set.value = 1234;

        if(control(handle, DOS64_IOCTL_WRITE_CONTROL, &set, sizeof(set)) != sizeof(set)) failed |= 1 << 4;
        if(control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s)) != sizeof(s) || s.value != 1234) failed |= 1 << 5;

        // The device's own errors, and the kernel's.
        if(control(handle, DOS64_IOCTL_READ_CONTROL, &s, 4) != -DOS64_E_INVALID_DATA) failed |= 1 << 6;
        if(control(handle, DOS64_IOCTL_READ_CONTROL, &s, 0x10001) != -DOS64_E_INVALID_PARAMETER) failed |= 1 << 7;
        if(control(handle, DOS64_IOCTL_READ_CONTROL, (void *)0x10, sizeof(s)) != -DOS64_E_BAD_POINTER) failed |= 1 << 8;
        if(DOS64_CALL3(DOS64_SYS_IOCTL, handle, DOS64_IOCTL_READ_CONTROL, 0x10) != -DOS64_E_BAD_POINTER)
            failed |= 1 << 9;

        // A second open is told; a duplicate handle shares it, and only its last close is told.
        int64_t second = open_device("IOCTL$:");
        int64_t copy   = second >= 0 ? DOS64_CALL1(DOS64_SYS_DUPLICATE, second) : -1;

        if(second < 0 || copy < 0) failed |= 1 << 10;

        control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s));

        if(s.opens != 2 || s.closes != 0) failed |= 1 << 11;

        DOS64_CALL1(DOS64_SYS_CLOSE, copy);
        control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s));

        if(s.closes != 0) failed |= 1 << 12;

        DOS64_CALL1(DOS64_SYS_CLOSE, second);
        control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s));

        if(s.opens != 2 || s.closes != 1) failed |= 1 << 13;

        // An open the device refuses fails with its code, and is not closed after.
        set        = s;
        set.refuse = 1;
        control(handle, DOS64_IOCTL_WRITE_CONTROL, &set, sizeof(set));

        if(open_device("IOCTL$") != -DOS64_E_ACCESS_DENIED) failed |= 1 << 14;

        set.refuse = 0;
        control(handle, DOS64_IOCTL_WRITE_CONTROL, &set, sizeof(set));
        control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s));

        if(s.refused != 1 || s.opens != 2 || s.closes != 1) failed |= 1 << 15;

        // Reading the device still reads its data.
        if(DOS64_CALL3(DOS64_SYS_READ, handle, buffer, sizeof(buffer)) != 5 || buffer[0] != 'i') failed |= 1 << 16;

        DOS64_CALL1(DOS64_SYS_CLOSE, handle);

        // Its last close was told: a new open sees it.
        if((handle = open_device("IOCTL$")) < 0) failed |= 1 << 17;

        control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s));

        if(s.opens != 3 || s.closes != 2) failed |= 1 << 18;

        DOS64_CALL1(DOS64_SYS_CLOSE, handle);
    }

    // OLDABI$, added as a driver built before ABI 20 adds it: no IOCTLs, and its data as before.
    if((handle = open_device("OLDABI$")) < 0)
        failed |= 1 << 19;
    else
    {
        int64_t info = info_of(handle);

        if(!(info & DOS64_DEVICE_CHAR) || (info & DOS64_DEVICE_IOCTL)) failed |= 1 << 20;
        if(control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s)) != -DOS64_E_INVALID_FUNCTION) failed |= 1 << 21;
        if(control(handle, DOS64_IOCTL_WRITE_CONTROL, &s, sizeof(s)) != -DOS64_E_INVALID_FUNCTION) failed |= 1 << 22;
        if(DOS64_CALL3(DOS64_SYS_READ, handle, buffer, sizeof(buffer)) != 3 || buffer[0] != 'o') failed |= 1 << 23;

        DOS64_CALL1(DOS64_SYS_CLOSE, handle);
    }

    // A built-in device and a file have no control channel.
    if((handle = open_device("NUL")) < 0 || (info_of(handle) & DOS64_DEVICE_IOCTL) ||
       control(handle, DOS64_IOCTL_READ_CONTROL, &s, sizeof(s)) != -DOS64_E_INVALID_FUNCTION)
        failed |= 1 << 24;

    DOS64_CALL1(DOS64_SYS_CLOSE, handle);

    if((handle = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\TESTS\\CHRTEST.EXE", DOS64_OPEN_READ, 0)) < 0 ||
       control(handle, DOS64_IOCTL_WRITE_CONTROL, &s, sizeof(s)) != -DOS64_E_INVALID_FUNCTION)
        failed |= 1 << 25;

    DOS64_CALL1(DOS64_SYS_CLOSE, handle);

    return test_report("CHRTEST.EXE", failed);
}