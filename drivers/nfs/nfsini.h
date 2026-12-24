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
 * @file nfsini.h
 * @brief NFS.INI: AUTH_SYS's user and groups, the ports and the rest of an export's settings (D397).
 *
 * The file is read at each attachment, so that a change takes effect at the next NET USE. Its syntax is the other INI
 * files': `[Section]`, `Key=Value`, blanks around `=` dropped, `;` comments, names of sections and keys compared
 * without regard to case. An export's settings come from `[server:/export]` (the server without regard to case, the
 * export exactly), then `[server]`, then `[Default]`, each key from the first of them that has it; a key none has keeps
 * its default. An unknown key or a bad value is told to the caller's warning function and ignored.
 */

#ifndef DOS64_NFS_NFSINI_H
#define DOS64_NFS_NFSINI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NFSINI_GROUPS_MAX   16   ///< AUTH_SYS's supplementary groups, at most.
#define NFSINI_MACHINE_MAX  255  ///< AUTH_SYS's machine name, at most.
#define NFSINI_NAME_MAX     127  ///< Domain=, User= and Group=, at most.
#define NFSINI_DEFAULT_ID   65534u
#define NFSINI_VERSION_AUTO 0
#define NFSINI_VERSION_3    30
#define NFSINI_VERSION_40   40
#define NFSINI_VERSION_41   41

    /** An export's settings. */
    typedef struct
    {
        uint32_t uid, gid;
        uint32_t groups[NFSINI_GROUPS_MAX];
        uint32_t group_count;
        char     machine[NFSINI_MACHINE_MAX + 1];       ///< Empty for the computer's name.
        uint8_t  version;                               ///< NFSINI_VERSION_*.
        uint16_t port, mount_port, nlm_port, nsm_port;  ///< 0: asked of rpcbind.
        uint16_t rpcbind_port;
        char     domain[NFSINI_NAME_MAX + 1], user[NFSINI_NAME_MAX + 1], group[NFSINI_NAME_MAX + 1];
        bool     hide_dot_files, sync, secure;
    } nfsini_settings;

    /** Told of each line it ignores: its number from 1 and why, for the log. */
    typedef void (*nfsini_warning)(void *context, unsigned line, const char *why);

    /** The defaults: UID and GID 65534, no groups, Auto, rpcbind on 111, dot files hidden, unstable writes. */
    void nfsini_defaults(nfsini_settings *settings);

    /**
     * Reads @p length bytes of NFS.INI's @p text into @p settings, which hold the defaults or what an earlier file
     * gave, for @p export of @p server; @p warning, which may be NULL, is told of what is ignored.
     */
    void nfsini_read(nfsini_settings *settings, const char *text, size_t length, const char *server,
                     const char *export_path, nfsini_warning warning, void *context);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NFS_NFSINI_H