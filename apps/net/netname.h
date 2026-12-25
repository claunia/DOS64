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
 * @file netname.h
 * @brief The names of network drives NET takes, and which network client takes each.
 *
 * NET USE takes six forms of names for servers, and no others: SMB's \\SERVER\SHARE and smb://server/share, NFS's
 * server:/export and nfs://server/export, AFP's server:volume, a colon and no slash, and afp://server/volume, which is
 * Apple's AFP URL, afp://[user[;AUTH=method]@]server[:port]/volume, its %XX escapes allowed and a password never; one
 * for the virtual machine's host, VirtualBox's shared folders' vboxsf://folder, its %XX escapes allowed; and two for
 * VMware's shared folders, .host:/share, the name VMware's own guests give them, the server ".host" no network's, and
 * its URL form vmware://share. Each form tells the client: "SMB", "NFS", "AFP", "VBOXSF" or "VMHGFS", the file system
 * driver NET attaches the drive to. A server of one letter is a drive, never a server. NET VIEW, NET TIME and NET
 * PASSWORD name a server alone in the same forms, NET VIEW vboxsf:// VirtualBox's host and NET VIEW .host: or vmware://
 * VMware's. Nothing here calls DOS64, so that the host's tests build it as it is.
 */

#ifndef DOS64_NET_NETNAME_H
#define DOS64_NET_NETNAME_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The network client a name is for. */
    typedef enum
    {
        NETNAME_NONE,    ///< Not a network name.
        NETNAME_SMB,     ///< SMB.IFS, FS_NAME "SMB".
        NETNAME_NFS,     ///< NFS.IFS, FS_NAME "NFS".
        NETNAME_AFP,     ///< AFP.IFS, FS_NAME "AFP".
        NETNAME_VBOXSF,  ///< VBOXSF.IFS, FS_NAME "VBOXSF": VirtualBox's shared folders.
        NETNAME_VMHGFS   ///< VMHGFS.IFS, FS_NAME "VMHGFS": VMware's shared folders.
    } netname_client;

    /** What reading a name found. */
    typedef enum
    {
        NETNAME_OK,
        NETNAME_UNKNOWN,     ///< None of the forms.
        NETNAME_DRIVE,       ///< A one-letter "server", which is a drive: "C:share", "C:/dir".
        NETNAME_NO_SERVER,   ///< The server is missing: "\\\\\\share", "smb:///share", ":share".
        NETNAME_NO_SHARE,    ///< The share, export, volume or folder is missing: "\\\\server", "vboxsf://".
        NETNAME_SHARE,       ///< A share where a server alone is wanted: NET VIEW \\\\server\\share.
        NETNAME_PORT,        ///< A port where none is taken (smb://, nfs://), or a port that is not a number.
        NETNAME_USER,        ///< A user in an smb:// or nfs:// name.
        NETNAME_PASSWORD,    ///< A password in an afp:// name.
        NETNAME_BAD_ESCAPE,  ///< A % not followed by two hexadecimal digits in an afp:// or vboxsf:// name.
        NETNAME_TOO_LONG     ///< Longer than the 259 characters a name may have.
    } netname_status;

    /** A name read: its client, and the name to send to it. */
    typedef struct
    {
        netname_client client;
        char           name[260];  ///< "\\\\server\\share" for SMB's two forms; the others as typed.
    } netname;

    /**
     * Reads @p text as the name of a share, export or volume for NET USE: NETNAME_OK and @p out filled, or why not.
     * smb://server/share/path becomes \\server\share\path; the other forms are sent as typed.
     */
    netname_status netname_parse(const char *text, netname *out);

    /**
     * Reads @p text as a server alone, for NET VIEW, NET TIME and NET PASSWORD: \\server or smb://server, as \\server,
     * for SMB; server:, server:/ or nfs://server for NFS; afp://[user[;AUTH=method]@]server[:port] for AFP, as typed;
     * vboxsf:// for VirtualBox's host; .host:, .host:/ or vmware:// for VMware's shared folders.
     */
    netname_status netname_server(const char *text, netname *out);

    /** The client's driver, as "SMB.IFS", for messages. */
    const char *netname_driver(netname_client client);

    /** The FSD's name, "SMB", "NFS", "AFP", "VBOXSF" or "VMHGFS", that DOS64_SYS_FS_ATTACH and DOS64_SYS_FS_CTL take.
     */
    const char *netname_fsd(netname_client client);

    /** Writes into @p line why @p text is refused, in words, with the forms NET takes: @p line. */
    char *netname_message(netname_status status, const char *text, bool server, char *line, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_NETNAME_H