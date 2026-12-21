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
 * @file drvtest.c
 * @brief Checks loadable drivers: DEVLOAD loads SAMPLE.SYS, whose SAMPLE$ device is then read and written; the failure
 * mask goes to AUX.
 *
 * Needs C:\\DOS64\\DEVLOAD.EXE and C:\\DEV\\SAMPLES\\DRIVER\\SAMPLE.SYS, which the SDK builds.
 */

#include <ioctl.h>
#include "dos64.h"

static const char greeting[] = "Hello from SAMPLE.SYS\r\n";

int main(dos64_pib *pib)
{
    int  failed = 0;
    char buffer[64];

    (void)pib;

    // DEVLOAD loads the driver and ends with 0; a program is no driver, and makes it end with 1.
    if(DOS64_CALL3(DOS64_SYS_EXEC, "C:\\DOS64\\DEVLOAD.EXE", "/Q C:\\DEV\\SAMPLES\\DRIVER\\SAMPLE.SYS from DRVTEST",
                   0) != 0)
        failed |= 1 << 0;
    if((DOS64_CALL3(DOS64_SYS_EXEC, "C:\\DOS64\\DEVLOAD.EXE", "/Q C:\\DEV\\SAMPLES\\HELLO\\HELLO.EXE", 0) & 0xFF) != 1)
        failed |= 1 << 1;
    if(DOS64_CALL2(DOS64_SYS_LOAD_DRIVER, "C:\\NOTHERE.SYS", "") != -DOS64_E_FILE_NOT_FOUND) failed |= 1 << 2;

    // The device the driver added: the greeting, then the end.
    int64_t handle = DOS64_CALL3(DOS64_SYS_OPEN, "SAMPLE$", DOS64_OPEN_READ_WRITE, 0);
    int64_t got    = handle >= 0 ? DOS64_CALL3(DOS64_SYS_READ, handle, buffer, sizeof(buffer)) : -1;

    if(handle < 0 || got != (int64_t)sizeof(greeting) - 1) failed |= 1 << 3;

    for(int64_t i = 0; i < got && i < (int64_t)sizeof(greeting) - 1; i++)
        if(buffer[i] != greeting[i]) failed |= 1 << 4;

    if(handle >= 0 && DOS64_CALL3(DOS64_SYS_READ, handle, buffer, sizeof(buffer)) != 0) failed |= 1 << 5;
    if(handle < 0 || DOS64_CALL3(DOS64_SYS_WRITE, handle, "ping", 4) != 4) failed |= 1 << 6;
    if(handle < 0 || !(DOS64_CALL3(DOS64_SYS_IOCTL, handle, DOS64_IOCTL_GET_INFO, 0) & DOS64_DEVICE_CHAR))
        failed |= 1 << 7;

    DOS64_CALL1(DOS64_SYS_CLOSE, handle);

    return test_report("DRVTEST.EXE", failed);
}