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
 * @file netctl.h
 * @brief DOS64's network FS_FSCTL functions, 0x8100 to 0x81FF, as the kernel passes them to a remote FSD, from NET's
 * system calls and from programs' DOS64_SYS_FS_CTL alike (D392).
 */

#ifndef DOS64_NET_CORE_NETCTL_H
#define DOS64_NET_CORE_NETCTL_H

#include <stdbool.h>
#include <stdint.h>

#include "fs/ifs.h"

#define NETCTL_FIRST 0x8100  ///< The first of the network's functions.
#define NETCTL_LAST  0x81FF  ///< The last of them.

/** Whether @p function is one of the network's, which programs may send. */
static inline bool netctl_function(uint32_t function) { return function >= NETCTL_FIRST && function <= NETCTL_LAST; }

/**
 * Sends the network function @p function to @p fsd, routed by @p type, its parameters and data in the kernel's memory:
 * the parameters checked as NET's calls check them and given NET LOGON's logon where they name no user, never given
 * back; FSCTL_FUNC_NET_PASSWORD's new password then the logon's when it changed the logon's user's. @p *data_length
 * gets the bytes the FSD returned, which may be more than @p data_size for FSCTL_FUNC_NET_VIEW. 0, or an error code:
 * ERROR_INVALID_FUNCTION when not routed by the FSD's name, DOS64_E_NO_REDIRECTOR for an FSD that is not remote,
 * ERROR_NOT_SUPPORTED for a function the kernel does not know.
 */
int netctl_send(const ifs_fsd *fsd, unsigned short type, unsigned short function, void *parameters,
                unsigned long parameters_length, void *data, unsigned long data_size, unsigned long *data_length);

#endif  // DOS64_NET_CORE_NETCTL_H