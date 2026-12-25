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
 * @file logon.h
 * @brief AFP's logons over a DSI session: the UAMs No User Authent, Cleartxt Passwrd, Randnum Exchange, 2-Way
 * Randnum, Microsoft V1.0, MS2.0, MS3.0, DHCAST128 and DHX2, with FPLogin, FPLoginExt and FPLoginCont; FPLogout;
 * FPChangePassword (D398).
 *
 * As Apple's AFP Programming Guide gives the UAMs: Randnum Exchange encrypts the server's eight random bytes with DES,
 * the password as key, and 2-Way Randnum, its bytes shifted left one bit, has the server encrypt eight bytes of the
 * client's too; DHCAST128 and DHX2 agree on a key by Diffie-Hellman (DHCAST128 on a fixed 128-bit prime, DHX2 on the
 * server's), check each other's nonces encrypted with CAST-128 in CBC, and send the password encrypted. The guest logs
 * on with FPLogin; AFP 2 logs on with FPLogin, the user's name a Pascal string, and AFP 3 with FPLoginExt, the name
 * UTF-8. Names and passwords come in the encoding the version needs: the caller converts them.
 *
 * Microsoft's UAMs, Services for Macintosh's, as their exchanges and Microsoft's UAM showed them (D398): FPLogin
 * carries the user's name and the computer's, the server answers with eight random bytes and a table of its OEM code
 * page for the Macintosh characters 80h to FFh; Microsoft V1.0 answers with LM's response, MS2.0 and MS3.0 with
 * LMv2's (lib/smb's NTLM). Their password changes are LM's hashes (Microsoft V1.0), SAMR's OEM change (MS2.0) and its
 * Unicode change (MS3.0), each on a session of its own, logged on first.
 *
 * Each call gives one number: AFP's result code (0, or a negative kFP* code the server answered), or a positive
 * AFP_E_* code of a failure below or beside AFP. Freestanding, for AFP.IFS and the host's tests.
 */

#ifndef DOS64_AFP_LOGON_H
#define DOS64_AFP_LOGON_H

#include "afpsrv.h"
#include "dsi.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define AFP_E_DSI(status)          (0x10000 + (int32_t)(status))  ///< DSI failed: the dsi_status.
#define AFP_E_BAD_REPLY            0x20001                        ///< The server's reply cannot be read.
#define AFP_E_SERVER_NOT_AUTHENTIC 0x20002  ///< The server does not know the password (2-Way Randnum) or the key.
#define AFP_E_PASSWORD_TOO_LONG    0x20003  ///< Longer than the UAM carries.
#define AFP_E_NO_MEMORY            0x20004  ///< Diffie-Hellman's numbers found no memory.
#define AFP_E_NAME_TOO_LONG        0x20005  ///< The user's name does not fit the request.
#define AFP_E_BAD_UAM              0x20006  ///< A UAM AFP.IFS does not know, or one without what the call needs.
#define AFP_E_PASSWORD_CHARACTER   0x20007  ///< The password has a character the server's code page lacks.

#define AFP_DHX2_PRIME_MAX 512  ///< DHX2's prime, at most 4096 bits.

    /** Who logs on, and how. */
    typedef struct
    {
        afp_version    version;
        afp_uam        uam;
        const char    *uam_name;  ///< The UAM as the server spells it (afp_server_info's), or NULL for Apple's.
        const char    *user;      ///< UTF-8 on AFP 3, the Macintosh encoding on AFP 2; unused by the guest.
        const uint8_t *password;
        size_t         password_length;
        void (*random)(void *context, void *data, size_t length);  ///< Random bytes, for the UAMs' secrets.
        void       *random_context;
        const char *workstation;    ///< Microsoft's UAMs: the computer's name FPLogin gives, or NULL for none.
        const char *utf8_user;      ///< MS2.0 and MS3.0: the user's name in UTF-8, "DOMAIN\user" or "user".
        const char *utf8_password;  ///< MS2.0 and MS3.0: the password in UTF-8, NUL-terminated.
    } afp_logon;

    /** Logs on to the server of @p dsi, an open session. */
    int32_t afp_login(dsi_session *dsi, const afp_logon *logon);

    /** FPLogout. */
    int32_t afp_logout(dsi_session *dsi);

    /**
     * FPChangePassword with @p logon's UAM (2-Way Randnum changes with Randnum Exchange): the old password is
     * @p logon's, the new one @p password, of @p length bytes, and @p utf8_password, the same in UTF-8, for MS3.0
     * (NULL for the others). Microsoft's UAMs log on first, as Microsoft's UAM does: @p dsi must be an open session not
     * logged on, which the server then closes or the caller does.
     */
    int32_t afp_change_password(dsi_session *dsi, const afp_logon *logon, const uint8_t *password, size_t length,
                                const char *utf8_password);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_AFP_LOGON_H