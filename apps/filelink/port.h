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
 * @file port.h
 * @brief FILELINK's serial port: the COM port it opens, as the link reads and writes it.
 */

#ifndef FILELINK_PORT_H
#define FILELINK_PORT_H

#include <stdbool.h>

#include "link.h"

/** Opens COMn at @p baud, 8 data bits, no parity, one stop bit and no flow control; false when it is not there. */
bool fl_port_open(unsigned port, unsigned long baud);

void fl_port_close(void);

/** The link's way to the port, for fl_init(). */
fl_io fl_port_io(void);

/** Turns a spinner at the cursor while the port is waited on: the slave's "Waiting...[ ]". */
void fl_port_spin(bool on);

/** Ctrl-C was pressed outside a wait: the next one gives up. */
void fl_port_break(void);

/** Whether Ctrl-C was pressed. */
bool fl_port_broken(void);

#endif