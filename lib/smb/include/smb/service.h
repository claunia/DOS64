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
 * @file service.h
 * @brief SERVER.EXE's multiplex service, SERVER, as NET calls it: its functions and what they take.
 *
 * NET and SERVER.EXE share one address space, as every program and TSR does, so a function's argument is a pointer
 * to the caller's memory. Functions answer with a negated DOS64 error when they fail.
 */

#ifndef DOS64_SMB_SERVICE_H
#define DOS64_SMB_SERVICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SMB_SERVICE "SERVER"

/// Functions.
#define SMB_SERVICE_RUNNING      0  ///< (): 1, when the server runs.
#define SMB_SERVICE_STOP         1  ///< (): ends the connections and unloads the server.
#define SMB_SERVICE_SHARE_LIST   2  ///< (smb_service_share_list *): fills it; the number of shares, IPC$ left out.
#define SMB_SERVICE_SHARE_ADD    3  ///< (const smb_service_share *): shares a directory, saved in SERVER.INI.
#define SMB_SERVICE_SHARE_DELETE 4  ///< (const char *name): stops sharing it, saved in SERVER.INI.
#define SMB_SERVICE_USER_LIST    5  ///< (smb_service_user_list *): fills it; the number of accounts.
#define SMB_SERVICE_USER_SET     6  ///< (const smb_service_user *): adds an account or changes its password.
#define SMB_SERVICE_USER_DELETE  7  ///< (const char *name): removes an account and ends its sessions.

    /** A share. */
    typedef struct
    {
        char     name[64];
        char     path[1024];  ///< Its directory, as DOS64 names it.
        char     remark[128];
        uint32_t encrypt;  ///< 1 when its traffic must be encrypted.
    } smb_service_share;

    /** Room for the list of shares. */
    typedef struct
    {
        uint32_t           capacity;  ///< Entries @c shares has room for.
        uint32_t           count;     ///< Set by the server: entries given.
        smb_service_share *shares;
    } smb_service_share_list;

    /** An account, as SMB_SERVICE_USER_SET takes it: the server keeps only the password's NT hash. */
    typedef struct
    {
        char     name[64];
        char     password[128];
        uint32_t add;  ///< 1 to add it, failing when it exists; 0 to change its password, failing when it does not.
    } smb_service_user;

    /** Room for the accounts' names. */
    typedef struct
    {
        uint32_t capacity;
        uint32_t count;
        char (*names)[64];
    } smb_service_user_list;

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_SERVICE_H