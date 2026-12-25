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
 * @file chardev.h
 * @brief Character devices: CON, AUX, PRN, NUL, CLOCK$, COM1 to COM4 and LPT1 to LPT3, whose names work in any
 * directory.
 */

#ifndef DOS64_KERNEL_DEV_CHARDEV_H
#define DOS64_KERNEL_DEV_CHARDEV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

typedef struct char_device
{
    const char *name;  ///< Upper case, without a colon.
    uint16_t    info;  ///< DOS64_DEVICE_* bits for IOCTL.
    uint16_t    port;  ///< COMn: n. LPTn: the I/O port.

    /** Reads up to @p length bytes; returns the bytes read, 0 at the end, or a negated DOS64_E_* code. */
    int64_t (*read)(const struct char_device *device, void *buffer, size_t length);

    /** Writes bytes; returns the bytes written or a negated DOS64_E_* code. */
    int64_t (*write)(const struct char_device *device, const void *buffer, size_t length);

    bool (*input_ready)(const struct char_device *device);

    const void *driver;  ///< A loaded driver's device this one stands for, or NULL.

    /** Optional: a program opened the device, as a file by its name: 0, or a negated DOS64_E_* code that refuses it. */
    int64_t (*open)(const struct char_device *device);

    /** Optional: an entry of the system file table open on the device closed, its last handle gone. */
    void (*close)(const struct char_device *device);

    /**
     * Optional: DOS64_IOCTL_READ_CONTROL or DOS64_IOCTL_WRITE_CONTROL on @p length bytes of @p buffer, the bytes moved
     * or a negated DOS64_E_* code. A device that has it has DOS64_DEVICE_IOCTL in its information.
     */
    int64_t (*ioctl)(const struct char_device *device, unsigned function, void *buffer, size_t length);
} char_device;

/** Finds a device by name, without regard to case; "CON" and "CON:" are the same. NULL when there is none. */
const char_device *chardev_find(const char *name);

/**
 * Adds a device, found before the built-in one of its name: 0, DOS64_E_FILE_EXISTS negated when an added device has
 * its name already, without regard to case, or DOS64_E_TOO_MANY_OPEN negated when there is no room for another.
 */
int64_t chardev_add(const char_device *device);

/** Whether a name, without a colon, is that of an added device. */
bool chardev_is_added(const char *name);

/** Whether a name, without a colon, is that of any device, DOS's own, the kernel's (such as KLOG$) or an added one. */
bool chardev_is_known(const char *name);

/** Device @p index in the order chardev_find() searches them: the added ones, latest first, then the built-in ones. */
const char_device *chardev_at(unsigned index);

/** A serial or parallel port's settings and status, by DOS64_PORT_* number; 0 or a negated DOS64_E_* code. */
int64_t chardev_port_get(unsigned number, dos64_port_settings *out);

/** Sets a port up, as MODE COMn and MODE LPTn do; 0 or a negated DOS64_E_* code. */
int64_t chardev_port_set(unsigned number, const dos64_port_settings *in);

#endif  // DOS64_KERNEL_DEV_CHARDEV_H