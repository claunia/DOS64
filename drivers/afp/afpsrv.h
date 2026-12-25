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
 * @file afpsrv.h
 * @brief What an AFP server says of itself, FPGetSrvrInfo's reply, and the choice of AFP's version and of the UAM
 * (D398).
 */

#ifndef DOS64_AFP_AFPSRV_H
#define DOS64_AFP_AFPSRV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The AFP versions AFP.IFS speaks, from the oldest. */
    typedef enum
    {
        AFP_VERSION_NONE = 0,
        AFP_VERSION_2_1,  ///< "AFPVersion 2.1", the first over TCP.
        AFP_VERSION_2_2,  ///< "AFP2.2"
        AFP_VERSION_2_3,  ///< "AFP2.3"
        AFP_VERSION_3_0,  ///< "AFPX03": UTF-8 names, 64-bit offsets, FPLoginExt.
        AFP_VERSION_3_1,  ///< "AFP3.1": FPEnumerateExt2, reconnection with a session token's time and ID.
        AFP_VERSION_3_2,  ///< "AFP3.2"
        AFP_VERSION_3_3,  ///< "AFP3.3"
        AFP_VERSION_COUNT
    } afp_version;

    /** The UAMs AFP.IFS knows, from the weakest. */
    typedef enum
    {
        AFP_UAM_NONE = 0,
        AFP_UAM_GUEST,      ///< "No User Authent"
        AFP_UAM_CLEARTEXT,  ///< "Cleartxt Passwrd"
        AFP_UAM_RANDNUM,    ///< "Randnum Exchange"
        AFP_UAM_TWO_WAY,    ///< "2-Way Randnum"
        AFP_UAM_MS1,        ///< "Microsoft V1.0", Services for Macintosh's: LM's challenge and response.
        AFP_UAM_MS2,        ///< "MS2.0", Windows 2000's: LMv2's response.
        AFP_UAM_MS3,        ///< "MS3.0", Windows Server 2003's: LMv2's response, NTLM's password change.
        AFP_UAM_DHCAST128,  ///< "DHCAST128"
        AFP_UAM_DHX2,       ///< "DHX2"
        AFP_UAM_COUNT
    } afp_uam;

#define AFP_SERVER_NAME_MAX 32  ///< A server's name, a Pascal string.
#define AFP_MACHINE_MAX     16  ///< Its machine type.

    /** FPGetSrvrInfo's reply, as far as AFP.IFS uses it. */
    typedef struct
    {
        char     machine[AFP_MACHINE_MAX + 1];   ///< Its hardware or system, in Mac Roman.
        char     name[AFP_SERVER_NAME_MAX + 1];  ///< Its name, in Mac Roman (or UTF-8 where the flags say so).
        char     utf8_name[256];                 ///< Its UTF-8 name, or empty.
        uint16_t flags;                          ///< AFP_SRVR_*.
        uint8_t  signature[16];                  ///< Zeros when it gives none.
        uint32_t versions;                       ///< 1 << afp_version for each version offered that AFP.IFS speaks.
        uint32_t uams;                           ///< 1 << afp_uam for each UAM offered that AFP.IFS knows.
        uint8_t  version_count, uam_count;       ///< Every version and UAM offered, known or not.
        char     uam_names[AFP_UAM_COUNT][33];   ///< Each known UAM as the server spells it, which FPLogin sends.
    } afp_server_info;

    /** Reads FPGetSrvrInfo's reply (DSIGetStatus's), of @p length bytes: false when it is broken. */
    bool afp_parse_server_info(const uint8_t *reply, size_t length, afp_server_info *info);

    /** The highest of @p versions (a mask of afp_version's bits), or AFP_VERSION_NONE. */
    afp_version afp_choose_version(uint32_t versions);

    /** A version's string, as FPLogin sends it. */
    const char *afp_version_string(afp_version version);

    /**
     * The UAM a name stands for, compared without regard to ASCII's case, AppleShare's and Netatalk's "2-Way Randnum
     * exchange" among them, or AFP_UAM_NONE.
     */
    afp_uam afp_uam_from_name(const char *name, size_t length);

    /** A UAM's string, as FPLogin sends it. */
    const char *afp_uam_string(afp_uam uam);

    /** The longest password a UAM carries, in bytes: 0 for the guest. */
    size_t afp_uam_password_max(afp_uam uam);

    /**
     * The UAM to try: the strongest of @p offered (a mask of afp_uam's bits) not in @p tried, whose password limit
     * @p password_length fits; the guest's alone without a user. Cleartxt Passwrd comes last. AFP_UAM_NONE when none
     * is left.
     */
    afp_uam afp_choose_uam(uint32_t offered, uint32_t tried, bool user, size_t password_length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_AFP_AFPSRV_H