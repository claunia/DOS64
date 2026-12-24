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
 * @file redirect.h
 * @brief The kernel's side of the network redirectors: NET's system calls, UNC names' shares and network printers on
 * the remote file system drivers (D131, D392).
 */

#ifndef DOS64_NET_CORE_REDIRECT_H
#define DOS64_NET_CORE_REDIRECT_H

#include <dos64/syscalls.h>
#include <fs/fs.h>

#include "fs/ifs.h"

/** Registers NET's system calls and DOS64_SYS_NET_PRINTER. */
void redirect_syscalls_init(void);

/** Puts NET LOGON's user, domain and password in @p use when it names no user. */
void redirect_fill_logon(dos64_net_use *use);

/** Puts NET LOGON's user and domain in @p user and @p domain, of 64 bytes each: false, and nothing put, without one. */
bool redirect_logon_user(char *user, char *domain);

/** Whether @p user is NET LOGON's user. */
bool redirect_is_logon_user(const char *user);

/** Gives NET LOGON's logon the password @p password, when there is one. */
void redirect_set_logon_password(const char *password);

/**
 * The VPB of the share a canonical UNC name names, "\\server\share\...", attaching it to its server's FSD when it is
 * not yet, with NET LOGON's logon; @p root gets the length of its "\\server\share". FS_NOT_DIRECTORY when no FSD takes
 * it, FS_LOCKED when its server refuses the logon.
 */
fs_status redirect_unc_share(const char *canonical, unsigned short *hvpb, unsigned short *root);

/**
 * Attaches LPTn, @p index 0 for LPT1, to the remote FSD @p fsd as the device \DEV\LPTn with FS_ATTACH, giving it
 * @p length bytes of @p data, and makes it a network printer whose share @p shown names: 0, or a negated DOS64_E_*
 * code.
 */
int64_t redirect_attach_printer(int index, const ifs_fsd *fsd, const char *shown, void *data, unsigned short length);

/** Detaches network printer LPTn, its job printed first: 0, or a negated DOS64_E_* code. */
int64_t redirect_detach_printer(int index);

/** The FSD LPTn is attached to, or NULL. */
const ifs_fsd *redirect_printer_fsd(int index);

#endif  // DOS64_NET_CORE_REDIRECT_H