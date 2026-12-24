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
 * @file devices.c
 * @brief Checks the character devices and IOCTL; the failure mask goes to AUX.
 *
 * COM2 must be present, as the test VM's second serial port, and COM4 absent, which is a critical error.
 *
 * CON's raw mode belongs to the device, not to the program: a shell waiting at its prompt has it on, so the test
 * starts in cooked mode and gives the mode back as it found it.
 */

#include <ioctl.h>
#include "dos64.h"

static int fail(const dos64_critical_error *e)
{
    (void)e;

    return DOS64_CRITICAL_FAIL;
}

int main(dos64_pib *pib)
{
    int     failed = 0;
    uint8_t clock[6];

    (void)pib;

    // CLOCK$: days since 1980, minutes, hours, hundredths and seconds.
    int64_t h = DOS64_CALL3(DOS64_SYS_OPEN, "CLOCK$", DOS64_OPEN_READ, 0);

    if(h < 0 || DOS64_CALL3(DOS64_SYS_READ, h, clock, sizeof(clock)) != 6) failed |= 1 << 0;

    dos64_time now;

    DOS64_CALL1(DOS64_SYS_GET_TIME, &now);

    // 2026-01-01 is day 16802.
    if((clock[0] | clock[1] << 8) < 16802 || clock[3] != now.hour || clock[3] > 23 || clock[2] > 59) failed |= 1 << 1;
    if(DOS64_CALL3(DOS64_SYS_IOCTL, h, DOS64_IOCTL_GET_INFO, 0) != (DOS64_DEVICE_CHAR | DOS64_DEVICE_CLOCK))
        failed |= 1 << 2;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    // CON: the standard handles, and raw mode, from cooked mode.
    int64_t mode = DOS64_CALL1(DOS64_SYS_CONSOLE_MODE, 0);

    if(DOS64_CALL3(DOS64_SYS_IOCTL, DOS64_STDIN, DOS64_IOCTL_GET_INFO, 0) !=
       (DOS64_DEVICE_CHAR | DOS64_DEVICE_STDIN | DOS64_DEVICE_STDOUT))
        failed |= 1 << 3;
    if(DOS64_CALL3(DOS64_SYS_IOCTL, DOS64_STDOUT, DOS64_IOCTL_SET_INFO, DOS64_DEVICE_RAW) != 0 ||
       !(DOS64_CALL3(DOS64_SYS_IOCTL, DOS64_STDOUT, DOS64_IOCTL_GET_INFO, 0) & DOS64_DEVICE_RAW) ||
       DOS64_CALL1(DOS64_SYS_CONSOLE_MODE, 0) != DOS64_CONSOLE_RAW)
        failed |= 1 << 4;

    DOS64_CALL1(DOS64_SYS_CONSOLE_MODE, mode > 0 ? DOS64_CONSOLE_RAW : 0);

    // A file: its drive, and input until its end.
    h = DOS64_CALL2(DOS64_SYS_CREATE, "C:\\TESTS\\IOCTL.TMP", 0);
    test_write(h, "x");

    if(DOS64_CALL3(DOS64_SYS_IOCTL, h, DOS64_IOCTL_GET_INFO, 0) != 2) failed |= 1 << 5;
    if(DOS64_CALL3(DOS64_SYS_IOCTL, h, DOS64_IOCTL_INPUT, 0) != 0) failed |= 1 << 6;

    DOS64_CALL3(DOS64_SYS_SEEK, h, 0, DOS64_SEEK_SET);

    if(DOS64_CALL3(DOS64_SYS_IOCTL, h, DOS64_IOCTL_INPUT, 0) != 1) failed |= 1 << 7;
    if(DOS64_CALL3(DOS64_SYS_IOCTL, h, 99, 0) != -DOS64_E_INVALID_FUNCTION) failed |= 1 << 8;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);
    DOS64_CALL1(DOS64_SYS_DELETE, "C:\\TESTS\\IOCTL.TMP");

    // Ports: COM2 is there, COM4 is not.
    h = DOS64_CALL3(DOS64_SYS_OPEN, "COM2", DOS64_OPEN_READ_WRITE, 0);

    if(h < 0 || test_write(h, "DEVICES.EXE: COM2 works\r\n") != 25) failed |= 1 << 9;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    // A device's name works after a directory that exists, with any extension; after one that does not, the path is
    // not found, as on MS-DOS, where IF EXIST dir\NUL asks whether a directory exists.
    if(DOS64_CALL3(DOS64_SYS_OPEN, "C:\\NODIR\\COM4.TXT", DOS64_OPEN_WRITE, 0) != -DOS64_E_PATH_NOT_FOUND)
        failed |= 1 << 11;

    h = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\TESTS\\COM4.TXT", DOS64_OPEN_WRITE, 0);

    // A port that is not there is a critical error; the handler fails it rather than the prompt asking.
    DOS64_CALL2(DOS64_SYS_SET_HANDLER, DOS64_HANDLER_CRITICAL_ERROR, fail);

    if(h < 0 || test_write(h, "x") != -DOS64_E_FAIL_ON_CRITICAL) failed |= 1 << 10;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    return test_report("DEVICES.EXE", failed);
}