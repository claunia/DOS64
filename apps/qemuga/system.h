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
 * @file system.h
 * @brief QEMUGA's system calls: what the agent's requests do on DOS64, through libdos64 (D401).
 */

#ifndef DOS64_APPS_QEMUGA_SYSTEM_H
#define DOS64_APPS_QEMUGA_SYSTEM_H

#include "agent.h"

/** The device the agent talks to the host through. */
typedef struct
{
    int64_t  handle;
    uint64_t sent, lost;  ///< Bytes written to the host, and lost when it took none.
} qga_transport;

/** Fills @p system with DOS64's calls, the answers going to @p transport. */
void qga_system_init(qga_system *system, qga_transport *transport);

#endif  // DOS64_APPS_QEMUGA_SYSTEM_H