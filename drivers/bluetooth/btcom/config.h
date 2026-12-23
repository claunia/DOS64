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
 * @file config.h
 * @brief BTCOM.SYS's command line (D385): its ports, each bound to a paired device's Serial Port service or waiting
 * as DOS64's own, how long a connection stays after its last use, and /Q.
 *
 *   DEVICE=BTCOM.SYS [COMn=address[,channel]]... [COMn=SERVER] [/IDLE:seconds] [/Q]
 *
 * With no port named, COM5 is DOS64's server port.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_BTCOM_CONFIG_H
#define DOS64_DRIVERS_BLUETOOTH_BTCOM_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The most ports a driver has.
#define BTCOM_PORTS 4

/// The idle time without /IDLE:, and its most.
#define BTCOM_IDLE_DEFAULT 10
#define BTCOM_IDLE_MAX     3600

/// btcom_config_parse()'s errors.
#define BTCOM_CONFIG_OK        0
#define BTCOM_CONFIG_SYNTAX    1  ///< Something that is no switch nor port.
#define BTCOM_CONFIG_NAME      2  ///< A port name that is not COM2 to COM9 (COM1 carries the kernel's log).
#define BTCOM_CONFIG_ADDRESS   3  ///< An address that is not six hexadecimal bytes.
#define BTCOM_CONFIG_CHANNEL   4  ///< A channel out of 1 to 30.
#define BTCOM_CONFIG_DUPLICATE 5  ///< A port named twice, or a second server port.
#define BTCOM_CONFIG_TOO_MANY  6  ///< More than BTCOM_PORTS ports.
#define BTCOM_CONFIG_IDLE      7  ///< /IDLE: out of 1 to BTCOM_IDLE_MAX seconds.

    /** A port the command line asks for. */
    typedef struct
    {
        char    name[5];     ///< COM2 to COM9.
        bool    server;      ///< DOS64's own, for a device that connects.
        uint8_t address[6];  ///< The device's, most significant byte first, as BLUETOOTH writes it.
        uint8_t channel;     ///< RFCOMM's server channel, 0 to find it with SDP.
    } btcom_port_config;

    /** The driver's command line. */
    typedef struct
    {
        btcom_port_config ports[BTCOM_PORTS];
        int               count;
        unsigned          idle;  ///< Seconds.
        bool              quiet;
        int               error;  ///< BTCOM_CONFIG_*.
        const char       *where;  ///< Where in the command line the error is.
    } btcom_config;

    /** Takes the command line apart: false, with the error and where it is, when it is wrong. */
    bool btcom_config_parse(const char *arguments, btcom_config *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_BTCOM_CONFIG_H